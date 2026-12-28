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
    float *weights;     /* one row of inputs for each output, the other way round when turned */
    float *bias;
} DenseLayer;

/* The last accumulator of one side with its king on one square, and the pieces it was made from.
   The next position with the king there differs by a few pieces only, and those are all that changes. */
typedef struct {
    uint64_t pieces[12];
    int32_t *values;
} CachedAccumulator;

/* The dense layers as real numbers, because the compiler can vectorize those.
   The engine searches with one thread, so the work arrays are kept here too. */
typedef struct {
    int ready;
    int clipped;            /* the accumulators are limited to 0..1 */
    float accumulator_scale;
    DenseLayer hidden1;
    DenseLayer hidden2;
    DenseLayer output;
    CachedAccumulator cache[2][64];     /* [side][king square], both seen from that side */
    int32_t *cache_values;
    int32_t *white_acc;
    int32_t *black_acc;
    uint16_t *active;       /* numbers of the inputs above 0 */
    uint16_t places[256][8];    /* for eight inputs: which are above 0, one after another */
    uint8_t *above;         /* 1 for each input above 0 */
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

/* Stores the weights of one input next to each other instead of those of one output. */
static int turn_layer(DenseLayer *layer)
{
    float *turned = (float *)malloc((size_t)layer->inputs * (size_t)layer->outputs * sizeof(float));

    if (!turned)
        return 1;
    for (int row = 0; row < layer->outputs; row++)
        for (int i = 0; i < layer->inputs; i++)
            turned[(size_t)i * (size_t)layer->outputs + (size_t)row] =
                layer->weights[(size_t)row * (size_t)layer->inputs + (size_t)i];
    free(layer->weights);
    layer->weights = turned;
    return 0;
}

/* Writes the numbers of the inputs above 0 to active, which has room for them and 7 more. No step depends
   on a guess of the processor: the inputs follow no pattern, and wrong guesses would cost most of the time. */
static int find_active(const float *input, int input_count, uint16_t *restrict active)
{
    uint8_t *restrict above = network.above;
    int count = 0, i = 0;

    for (int k = 0; k < input_count; k++)
        above[k] = input[k] > 0.0f;

    for (; i + 8 <= input_count; i += 8) {
        const uint16_t first = (uint16_t)i;
        const uint16_t *places;
        uint64_t eight;

        /* the multiplication gathers the eight bytes of 0 or 1 as bits in the highest byte */
        memcpy(&eight, above + i, sizeof(eight));
        places = network.places[(eight * 0x0102040810204080ULL) >> 56];
        for (int k = 0; k < 8; k++)
            active[count + k] = (uint16_t)(first + places[k]);
        count += __builtin_popcountll(eight);
    }
    for (; i < input_count; i++) {
        active[count] = (uint16_t)i;
        count += input[i] > 0.0f;
    }
    return count;
}

/* Adds inputs times their weights to the outputs of a turned layer. Many inputs are 0 after they were
   limited to 0..1. They cost nothing here, which makes this much faster than a full layer. */
static void add_inputs(const DenseLayer *layer, int first_input, const float *input, int input_count,
                       float *restrict output)
{
    const int outputs = layer->outputs;
    const float *weights = layer->weights + (size_t)first_input * (size_t)outputs;
    uint16_t *active = network.active;
    const int count = find_active(input, input_count, active);
    int n = 0;

    /* four at a time, to read and write the outputs less often */
    for (; n + 4 <= count; n += 4) {
        const float *a = weights + (size_t)active[n] * (size_t)outputs;
        const float *b = weights + (size_t)active[n + 1] * (size_t)outputs;
        const float *c = weights + (size_t)active[n + 2] * (size_t)outputs;
        const float *d = weights + (size_t)active[n + 3] * (size_t)outputs;
        const float va = input[active[n]], vb = input[active[n + 1]];
        const float vc = input[active[n + 2]], vd = input[active[n + 3]];

        for (int row = 0; row < outputs; row++)
            output[row] += a[row] * va + b[row] * vb + c[row] * vc + d[row] * vd;
    }
    for (; n < count; n++) {
        const float *a = weights + (size_t)active[n] * (size_t)outputs;
        const float va = input[active[n]];

        for (int row = 0; row < outputs; row++)
            output[row] += a[row] * va;
    }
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
        !(network.clipped && turn_layer(&network.hidden1)) &&
        !prepare_layer(&network.hidden2, hidden1_dim, hidden2_dim,
                       TCE_NNUE_TENSOR_HIDDEN2_WEIGHT, scales->hidden2_weight,
                       TCE_NNUE_TENSOR_HIDDEN2_BIAS, scales->hidden2_bias) &&
        !turn_layer(&network.hidden2) &&
        !prepare_layer(&network.output, hidden2_dim, 1,
                       TCE_NNUE_TENSOR_OUTPUT_WEIGHT, scales->output_weight,
                       TCE_NNUE_TENSOR_OUTPUT_BIAS, scales->output_bias) &&
        (network.cache_values = (int32_t *)calloc((size_t)half_dim * 2 * 64, sizeof(int32_t))) &&
        (network.white_acc = (int32_t *)malloc((size_t)half_dim * sizeof(int32_t))) &&
        (network.black_acc = (int32_t *)malloc((size_t)half_dim * sizeof(int32_t))) &&
        (network.active = (uint16_t *)malloc((size_t)((half_dim > hidden1_dim ? half_dim : hidden1_dim) + 7) * sizeof(uint16_t))) &&
        (network.above = (uint8_t *)malloc((size_t)(half_dim > hidden1_dim ? half_dim : hidden1_dim))) &&
        (network.hidden1_input = (float *)malloc((size_t)half_dim * 2 * sizeof(float))) &&
        (network.hidden1_output = (float *)malloc((size_t)hidden1_dim * sizeof(float))) &&
        (network.hidden2_output = (float *)malloc((size_t)hidden2_dim * sizeof(float)));

    if (!network.ready) {
        fprintf(stderr, "tce_nnue: out of memory\n");
        tce_nnue_network_free();
        return 1;
    }

    for (int above = 0; above < 256; above++)
        for (int k = 0, count = 0; k < 8; k++)
            if (above >> k & 1)
                network.places[above][count++] = (uint16_t)k;

    /* an empty board has an accumulator of zeros */
    for (int i = 0; i < 2 * 64; i++)
        network.cache[i / 64][i % 64].values = network.cache_values + (size_t)i * (size_t)half_dim;
    return 0;
}

void tce_nnue_network_free(void)
{
    DenseLayer *layers[] = { &network.hidden1, &network.hidden2, &network.output };

    for (int i = 0; i < 3; i++) {
        free(layers[i]->weights);
        free(layers[i]->bias);
    }
    free(network.cache_values);
    free(network.white_acc);
    free(network.black_acc);
    free(network.active);
    free(network.above);
    free(network.hidden1_input);
    free(network.hidden1_output);
    free(network.hidden2_output);
    memset(&network, 0, sizeof(network));
}

/* The score from the accumulators of the side to move and of the opponent. */
static int score_from_accumulators(const int32_t *stm_acc, const int32_t *opp_acc,
                                   const TceNnueFileHeader *header)
{
    int half_dim = (int)header->half_dim;
    float output;

    if (network.clipped) {
        const float scale = network.accumulator_scale;
        float *restrict input = network.hidden1_input;

        for (int i = 0; i < half_dim; i++)
            input[i] = clipped_relu((float)stm_acc[i] * scale);
        for (int i = 0; i < half_dim; i++)
            input[half_dim + i] = clipped_relu((float)opp_acc[i] * scale);
        memcpy(network.hidden1_output, network.hidden1.bias, (size_t)network.hidden1.outputs * sizeof(float));
        add_inputs(&network.hidden1, 0, input, half_dim, network.hidden1_output);
        add_inputs(&network.hidden1, half_dim, input + half_dim, half_dim, network.hidden1_output);
    } else {
        for (int i = 0; i < half_dim; i++) {
            network.hidden1_input[i] = (float)stm_acc[i];
            network.hidden1_input[half_dim + i] = (float)opp_acc[i];
        }
        for (int row = 0; row < network.hidden1.outputs; row++)
            network.hidden1_output[row] = layer_output(&network.hidden1, row, network.hidden1_input);
    }
    for (int row = 0; row < network.hidden1.outputs; row++)
        network.hidden1_output[row] = clipped_relu(network.hidden1_output[row]);

    memcpy(network.hidden2_output, network.hidden2.bias, (size_t)network.hidden2.outputs * sizeof(float));
    add_inputs(&network.hidden2, 0, network.hidden1_output, network.hidden2.inputs, network.hidden2_output);
    for (int row = 0; row < network.hidden2.outputs; row++)
        network.hidden2_output[row] = clipped_relu(network.hidden2_output[row]);

    output = layer_output(&network.output, 0, network.hidden2_output) * (float)header->target_scale;

    /* an extreme network output must not overflow the integer score */
    if (output > TCE_NNUE_MAX_CP)
        output = TCE_NNUE_MAX_CP;
    if (output < -TCE_NNUE_MAX_CP)
        output = -TCE_NNUE_MAX_CP;

    return (int)lroundf(output);
}

static int lowest_square(uint64_t squares)
{
    return __builtin_ctzll(squares);
}

static const int32_t *updated_accumulator(const uint64_t pieces[12], int perspective,
                                          const TceNnueFileHeader *header)
{
    const int16_t *ft_weight = (const int16_t *)tensor_ptr(TCE_NNUE_TENSOR_FT_WEIGHT);
    const int half_dim = (int)header->half_dim;
    const int flip = perspective == 0 ? 0 : 63;
    const int king = lowest_square(pieces[perspective == 0 ? 5 : 11]) ^ flip;
    CachedAccumulator *cached = &network.cache[perspective][king];
    int32_t *values = cached->values;

    for (int piece = 0; piece < 12; piece++) {
        const int type = (piece + (perspective == 0 ? 0 : 6)) % 12;
        uint64_t changed = pieces[piece] ^ cached->pieces[piece];

        if (piece % 6 == 5 && !network.clipped)
            continue; /* the first version of the format has no king features */

        while (changed) {
            const int square = lowest_square(changed);
            const int feature = (king * 12 + type) * 64 + (square ^ flip);
            const int16_t *row = ft_weight + (size_t)feature * (size_t)half_dim;

            if (pieces[piece] >> square & 1) {
                for (int i = 0; i < half_dim; i++)
                    values[i] += row[i];
            } else {
                for (int i = 0; i < half_dim; i++)
                    values[i] -= row[i];
            }
            changed &= changed - 1;
        }
        cached->pieces[piece] = pieces[piece];
    }
    return values;
}

int tce_nnue_evaluate_board(const uint64_t pieces[12], int side_to_move, int *out_cp)
{
    const TceNnueFileHeader *header = tce_nnue_loader_header();
    const int32_t *accumulators[2];

    if (!network.ready || !header || !pieces[5] || !pieces[11])
        return 1;

    accumulators[0] = updated_accumulator(pieces, 0, header);
    accumulators[1] = updated_accumulator(pieces, 1, header);
    *out_cp = score_from_accumulators(accumulators[side_to_move], accumulators[!side_to_move], header);
    return 0;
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
    *out_cp = score_from_accumulators(stm_acc, opp_acc, header);
    return 0;
}
