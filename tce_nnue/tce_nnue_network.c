#include "tce_nnue_network.h"

#include "tce_nnue_accumulator.h"
#include "tce_nnue_features.h"
#include "tce_nnue_loader.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TCE_NNUE_MAX_CP 1000000.0f

typedef struct {
    int inputs;
    int outputs;
    float *weights;     /* one row of inputs for each output */
    float *bias;
} DenseLayer;

/* The dense layers as real numbers, because the compiler can vectorize those.
   The engine searches with one thread, so the work arrays are kept here too. */
typedef struct {
    int ready;
    int clipped;            /* the accumulators are limited to 0..1 */
    float accumulator_scale;
    DenseLayer hidden1;
    DenseLayer hidden2;
    DenseLayer output;
    int32_t *white_acc;
    int32_t *black_acc;
    float *hidden1_input;
    float *hidden1_output;
    float *hidden2_output;
} Network;

static Network network;

static float clipped_relu(float value)
{
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

static const void *tensor_ptr(int tensor_index)
{
    return tce_nnue_loader_payload() + tce_nnue_loader_tensors()[tensor_index].offset;
}

static int prepare_layer(DenseLayer *layer, int inputs, int outputs,
                         int weight_tensor, double weight_scale,
                         int bias_tensor, double bias_scale)
{
    const int16_t *weights = (const int16_t *)tensor_ptr(weight_tensor);
    const int32_t *bias = (const int32_t *)tensor_ptr(bias_tensor);
    size_t count = (size_t)inputs * (size_t)outputs;

    layer->inputs = inputs;
    layer->outputs = outputs;
    layer->weights = (float *)malloc(count * sizeof(float));
    layer->bias = (float *)malloc((size_t)outputs * sizeof(float));
    if (!layer->weights || !layer->bias)
        return 1;

    for (size_t i = 0; i < count; i++)
        layer->weights[i] = (float)(weights[i] * weight_scale);
    for (int i = 0; i < outputs; i++)
        layer->bias[i] = (float)(bias[i] * bias_scale);
    return 0;
}

static float layer_output(const DenseLayer *layer, int row, const float *input)
{
    const float *weights = layer->weights + (size_t)row * (size_t)layer->inputs;
    float sum = layer->bias[row];

    for (int i = 0; i < layer->inputs; i++)
        sum += weights[i] * input[i];
    return sum;
}

int tce_nnue_network_prepare(void)
{
    const TceNnueFileHeader *header = tce_nnue_loader_header();
    const TceNnueScales *scales = tce_nnue_loader_scales();
    int half_dim, hidden1_dim, hidden2_dim;
    double input_scale;

    tce_nnue_network_free();
    if (!tce_nnue_loader_is_loaded() || !header || !scales)
        return 1;

    half_dim = (int)header->half_dim;
    hidden1_dim = (int)header->hidden1_dim;
    hidden2_dim = (int)header->hidden2_dim;

    /* the accumulators hold whole numbers: their scale goes into the first layer,
       unless they are clipped, which needs their real values */
    network.clipped = header->format_version == TCE_NNUE_FORMAT_VERSION_CLIPPED;
    network.accumulator_scale = (float)scales->ft_weight;
    input_scale = network.clipped ? scales->hidden1_weight : scales->hidden1_bias;

    network.ready =
        !prepare_layer(&network.hidden1, half_dim * 2, hidden1_dim,
                       TCE_NNUE_TENSOR_HIDDEN1_WEIGHT, input_scale,
                       TCE_NNUE_TENSOR_HIDDEN1_BIAS, scales->hidden1_bias) &&
        !prepare_layer(&network.hidden2, hidden1_dim, hidden2_dim,
                       TCE_NNUE_TENSOR_HIDDEN2_WEIGHT, scales->hidden2_weight,
                       TCE_NNUE_TENSOR_HIDDEN2_BIAS, scales->hidden2_bias) &&
        !prepare_layer(&network.output, hidden2_dim, 1,
                       TCE_NNUE_TENSOR_OUTPUT_WEIGHT, scales->output_weight,
                       TCE_NNUE_TENSOR_OUTPUT_BIAS, scales->output_bias) &&
        (network.white_acc = (int32_t *)malloc((size_t)half_dim * sizeof(int32_t))) &&
        (network.black_acc = (int32_t *)malloc((size_t)half_dim * sizeof(int32_t))) &&
        (network.hidden1_input = (float *)malloc((size_t)half_dim * 2 * sizeof(float))) &&
        (network.hidden1_output = (float *)malloc((size_t)hidden1_dim * sizeof(float))) &&
        (network.hidden2_output = (float *)malloc((size_t)hidden2_dim * sizeof(float)));

    if (!network.ready) {
        fprintf(stderr, "tce_nnue: out of memory\n");
        tce_nnue_network_free();
        return 1;
    }
    return 0;
}

void tce_nnue_network_free(void)
{
    DenseLayer *layers[] = { &network.hidden1, &network.hidden2, &network.output };

    for (int i = 0; i < 3; i++) {
        free(layers[i]->weights);
        free(layers[i]->bias);
    }
    free(network.white_acc);
    free(network.black_acc);
    free(network.hidden1_input);
    free(network.hidden1_output);
    free(network.hidden2_output);
    memset(&network, 0, sizeof(network));
}

int tce_nnue_evaluate_sparse(
    const int *white_features,
    int white_count,
    const int *black_features,
    int black_count,
    int side_to_move,
    int *out_cp
)
{
    const TceNnueFileHeader *header = tce_nnue_loader_header();
    const int16_t *ft_weight;
    const int32_t *stm_acc;
    const int32_t *opp_acc;
    int half_dim;
    float output;

    if (!out_cp) {
        fprintf(stderr, "tce_nnue: null output pointer\n");
        return 1;
    }

    if (!network.ready || !header) {
        fprintf(stderr, "tce_nnue: no .tcennue file loaded\n");
        return 1;
    }

    if (side_to_move != 0 && side_to_move != 1) {
        fprintf(stderr, "tce_nnue: side_to_move must be 0 or 1\n");
        return 1;
    }

    if (tce_nnue_validate_features(white_features, white_count, (int)header->feature_count) ||
        tce_nnue_validate_features(black_features, black_count, (int)header->feature_count))
        return 1;

    ft_weight = (const int16_t *)tensor_ptr(TCE_NNUE_TENSOR_FT_WEIGHT);
    half_dim = (int)header->half_dim;
    if (tce_nnue_refresh_accumulator(ft_weight, half_dim, white_features, white_count,
                                     network.white_acc) ||
        tce_nnue_refresh_accumulator(ft_weight, half_dim, black_features, black_count,
                                     network.black_acc))
        return 1;

    stm_acc = side_to_move == 0 ? network.white_acc : network.black_acc;
    opp_acc = side_to_move == 0 ? network.black_acc : network.white_acc;
    for (int i = 0; i < half_dim; i++) {
        network.hidden1_input[i] = (float)stm_acc[i];
        network.hidden1_input[half_dim + i] = (float)opp_acc[i];
    }
    if (network.clipped)
        for (int i = 0; i < half_dim * 2; i++)
            network.hidden1_input[i] =
                clipped_relu(network.hidden1_input[i] * network.accumulator_scale);

    for (int row = 0; row < network.hidden1.outputs; row++)
        network.hidden1_output[row] =
            clipped_relu(layer_output(&network.hidden1, row, network.hidden1_input));

    for (int row = 0; row < network.hidden2.outputs; row++)
        network.hidden2_output[row] =
            clipped_relu(layer_output(&network.hidden2, row, network.hidden1_output));

    output = layer_output(&network.output, 0, network.hidden2_output) * (float)header->target_scale;

    /* an extreme network output must not overflow the integer score */
    if (output > TCE_NNUE_MAX_CP)
        output = TCE_NNUE_MAX_CP;
    if (output < -TCE_NNUE_MAX_CP)
        output = -TCE_NNUE_MAX_CP;

    *out_cp = (int)lroundf(output);
    return 0;
}
