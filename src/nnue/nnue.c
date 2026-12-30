/*
    Two designs of networks. Both add up 1024 numbers for each side of the board.

    The network of Stockfish 15.1:

    inputs    22528 for each side: 32 places of the own king (mirrored to the files e to h),
              11 kinds of pieces (the kings share one) and 64 squares
    sums      1024 numbers for each side, plus 8 for the material ("PSQT")
    layers    1024 -> 16 -> 32 -> 1, eight sets of them, chosen by the number of pieces

    TOTO's own network, trained by tools/nnue_train/bullet:

    inputs    12288 for each side: 16 areas of the own king (mirrored to the files a to d),
              12 kinds of pieces and 64 squares
    sums      1024 numbers for each side
    layers    1024 -> 1, and beside it 1024 -> 15 -> 32 -> 1; eight sets of them, chosen by the
              number of pieces. Networks of the first version have only the 1024 -> 1.

    Only the sums are expensive. A move changes two to four inputs, so they are updated from a
    similar position instead of being added up again.
*/

#include "nnue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(USE_AVX2)
    #include <immintrin.h>
#elif defined(USE_NEON)
    #include <arm_neon.h>
#endif

#define FILE_VERSION 0x7AF32F20u

/* number of the architecture */
#define ARCHITECTURE 0x1C102EF2u

#define INPUTS 22528
#define INPUTS_PER_KING 704
#define SUMS 1024
#define MATERIAL_SUMS 8
#define STACKS 8

#define HIDDEN_1 16
#define HIDDEN_1_USED 15
#define HIDDEN_2 32
#define HIDDEN_2_INPUTS 32

#define WEIGHT_SHIFT 6
#define OUTPUT_SCALE 16

/* the first layer reads its inputs in groups of four */
#define GROUPS (SUMS / 4)

#define MAX_PLIES 128
#define PIECES 12
#define MAX_CHANGES 32

/* TOTO's own networks */
#define OWN_MAGIC "TOTONET"
#define OWN_VERSION_SIMPLE 1u
#define OWN_VERSION_LAYERS 2u
#define OWN_KING_AREAS 16
#define OWN_INPUTS_PER_KING 768
#define OWN_INPUTS (OWN_KING_AREAS * OWN_INPUTS_PER_KING)

/* a value of 1.0 in the training is 255 in the sums, 64 in the weights of the layer, and
   255 * 255 / 512 in its inputs */
#define OWN_ONE 255
#define OWN_SHIFT 9
#define OWN_WEIGHT_ONE 64

#define ALIGNED __attribute__((aligned(64)))

/* head of a file of TOTO's own */
typedef struct {
    char magic[8];
    uint32_t version, sums, king_areas, outputs;
    float scale;                /* score for an output of 1.0 */
    uint8_t king_area[32];      /* area of the king for its rank * 4 + file */
    uint32_t checksum;          /* CRC-32 of the rest */
} own_header_t;

/* A network leaves the parts of the other design untouched, so they take no real memory. */
typedef struct {
    int own;                    /* 1 for a network of TOTO */

    struct {
        int8_t weight[STACKS][SUMS] ALIGNED;
        float bias[STACKS];
        float scale;
        uint8_t king_area[32];
    } layer;

    /* the layers beside it. The first is in "stack", because it is calculated like Stockfish's. */
    int layers;                 /* 1 if there are any */
    struct {
        float bias_1[HIDDEN_1_USED];
        float weight_2[2 * HIDDEN_1_USED][HIDDEN_2] ALIGNED;
        float bias_2[HIDDEN_2] ALIGNED;
        float weight_3[HIDDEN_2] ALIGNED;
        float bias_3;
    } deep[STACKS];

    int16_t bias[SUMS] ALIGNED;
    int16_t weight[INPUTS][SUMS] ALIGNED;
    int32_t material_weight[INPUTS][MATERIAL_SUMS] ALIGNED;

    struct {
        int8_t weight_1[GROUPS][HIDDEN_1][4] ALIGNED;
        int32_t bias_1[HIDDEN_1] ALIGNED;
        int8_t weight_2[HIDDEN_2_INPUTS / 4][HIDDEN_2][4] ALIGNED;
        int32_t bias_2[HIDDEN_2] ALIGNED;
        int8_t weight_3[HIDDEN_2] ALIGNED;
        int32_t bias_3;
    } stack[STACKS];
} network_t;

/* sums of one side for one position */
typedef struct {
    int16_t sum[SUMS] ALIGNED;
    int32_t material[MATERIAL_SUMS] ALIGNED;
    uint64_t bitboards[PIECES];
    int king;       /* square of the king of this side, -1 if nothing is stored */
} sums_t;

static network_t *network = NULL;

static void init_bits_set(void);

/* [ply][side], the positions on the way to the current one */
static sums_t line_sums[MAX_PLIES][2];

/* [side][square of its king], for positions that no other one is similar to */
static sums_t king_sums[2][64];

static void forget_sums(void)
{
    for (int side = 0; side < 2; side++)
    {
        for (int ply = 0; ply < MAX_PLIES; ply++)
            line_sums[ply][side].king = -1;

        /* a board without pieces */
        for (int square = 0; square < 64; square++)
        {
            memset(&king_sums[side][square], 0, sizeof(sums_t));
            memcpy(king_sums[side][square].sum, network->bias, sizeof(network->bias));
            king_sums[side][square].king = square;
        }
    }
}

/* the file is little endian, like every computer TOTO runs on */
static int read_bytes(FILE *file, void *data, size_t size)
{
    return fread(data, 1, size, file) == size;
}

static uint32_t add_to_checksum(uint32_t checksum, const void *data, size_t size)
{
    static uint32_t table[256];
    const uint8_t *bytes = (const uint8_t *)data;

    if (table[1] == 0)
        for (uint32_t i = 0; i < 256; i++)
        {
            table[i] = i;
            for (int bit = 0; bit < 8; bit++)
                table[i] = (table[i] >> 1) ^ ((table[i] & 1) ? 0xEDB88320u : 0);
        }

    checksum = ~checksum;
    for (size_t i = 0; i < size; i++)
        checksum = table[(checksum ^ bytes[i]) & 255] ^ (checksum >> 8);
    return ~checksum;
}

static int read_with_checksum(FILE *file, void *data, size_t size, uint32_t *checksum)
{
    if (!read_bytes(file, data, size))
        return 0;
    *checksum = add_to_checksum(*checksum, data, size);
    return 1;
}

/* the layers beside the single one, in the order the training program writes them */
static int read_own_layers(FILE *file, network_t *net, uint32_t *checksum)
{
    static int8_t weights_1[STACKS][HIDDEN_1_USED][SUMS];
    static struct {
        float bias_1[STACKS][HIDDEN_1_USED];
        float weight_2[STACKS][HIDDEN_2][2 * HIDDEN_1_USED];
        float bias_2[STACKS][HIDDEN_2];
        float weight_3[STACKS][HIDDEN_2];
        float bias_3[STACKS];
    } rest;

    if (!read_with_checksum(file, weights_1, sizeof(weights_1), checksum) ||
        !read_with_checksum(file, &rest, sizeof(rest), checksum))
        return 0;

    for (int stack = 0; stack < STACKS; stack++)
    {
        /* output 16 is the single layer, so that both are calculated together */
        for (int output = 0; output < HIDDEN_1; output++)
            for (int input = 0; input < SUMS; input++)
                net->stack[stack].weight_1[input / 4][output][input % 4] =
                    output < HIDDEN_1_USED ? weights_1[stack][output][input] : net->layer.weight[stack][input];

        for (int output = 0; output < HIDDEN_2; output++)
            for (int input = 0; input < 2 * HIDDEN_1_USED; input++)
                net->deep[stack].weight_2[input][output] = rest.weight_2[stack][output][input];

        memcpy(net->deep[stack].bias_1, rest.bias_1[stack], sizeof(rest.bias_1[stack]));
        memcpy(net->deep[stack].bias_2, rest.bias_2[stack], sizeof(rest.bias_2[stack]));
        memcpy(net->deep[stack].weight_3, rest.weight_3[stack], sizeof(rest.weight_3[stack]));
        net->deep[stack].bias_3 = rest.bias_3[stack];
    }

    return 1;
}

static int read_own_network(FILE *file, network_t *net)
{
    own_header_t header;

    if (!read_bytes(file, &header, sizeof(header)) || memcmp(header.magic, OWN_MAGIC, sizeof(header.magic)) != 0 ||
        (header.version != OWN_VERSION_SIMPLE && header.version != OWN_VERSION_LAYERS) ||
        header.sums != SUMS || header.king_areas != OWN_KING_AREAS ||
        header.outputs != STACKS || !(header.scale > 0 && header.scale < 100000))
        return 0;

    for (int place = 0; place < 32; place++)
        if (header.king_area[place] >= OWN_KING_AREAS)
            return 0;

    uint32_t checksum = 0;
    net->layers = header.version == OWN_VERSION_LAYERS;

    if (!read_with_checksum(file, net->bias, sizeof(net->bias), &checksum) ||
        !read_with_checksum(file, net->weight, OWN_INPUTS * sizeof(net->weight[0]), &checksum) ||
        !read_with_checksum(file, net->layer.weight, sizeof(net->layer.weight), &checksum) ||
        !read_with_checksum(file, net->layer.bias, sizeof(net->layer.bias), &checksum) ||
        (net->layers && !read_own_layers(file, net, &checksum)) ||
        fgetc(file) != EOF || checksum != header.checksum)
        return 0;

    net->layer.scale = header.scale;
    memcpy(net->layer.king_area, header.king_area, sizeof(header.king_area));
    net->own = 1;
    return 1;
}

static int read_stockfish_network(FILE *file, network_t *net)
{
    uint32_t header[3], hash;

    if (!read_bytes(file, header, sizeof(header)) || header[0] != FILE_VERSION ||
        header[1] != ARCHITECTURE)
        return 0;

    /* skip the description */
    if (header[2] > 65536 || fseek(file, header[2], SEEK_CUR) != 0)
        return 0;

    if (!read_bytes(file, &hash, sizeof(hash)) ||
        !read_bytes(file, net->bias, sizeof(net->bias)) ||
        !read_bytes(file, net->weight, sizeof(net->weight)) ||
        !read_bytes(file, net->material_weight, sizeof(net->material_weight)))
        return 0;

    for (int stack = 0; stack < STACKS; stack++)
    {
        int8_t weights_1[HIDDEN_1][SUMS], weights_2[HIDDEN_2][HIDDEN_2_INPUTS];

        if (!read_bytes(file, &hash, sizeof(hash)) ||
            !read_bytes(file, net->stack[stack].bias_1, sizeof(net->stack[stack].bias_1)) ||
            !read_bytes(file, weights_1, sizeof(weights_1)) ||
            !read_bytes(file, net->stack[stack].bias_2, sizeof(net->stack[stack].bias_2)) ||
            !read_bytes(file, weights_2, sizeof(weights_2)) ||
            !read_bytes(file, &net->stack[stack].bias_3, sizeof(net->stack[stack].bias_3)) ||
            !read_bytes(file, net->stack[stack].weight_3, sizeof(net->stack[stack].weight_3)))
            return 0;

        /* groups of four inputs come first in memory */
        for (int output = 0; output < HIDDEN_1; output++)
            for (int input = 0; input < SUMS; input++)
                net->stack[stack].weight_1[input / 4][output][input % 4] = weights_1[output][input];

        for (int output = 0; output < HIDDEN_2; output++)
            for (int input = 0; input < HIDDEN_2_INPUTS; input++)
                net->stack[stack].weight_2[input / 4][output][input % 4] = weights_2[output][input];
    }

    /* Stockfish 15 used the same number and size, but had only the first 15 of the 30 inputs in the second layer */
    int used = 0;
    for (int stack = 0; stack < STACKS; stack++)
        for (int input = HIDDEN_1_USED; input < 2 * HIDDEN_1_USED; input++)
            for (int output = 0; output < HIDDEN_2; output++)
                used |= net->stack[stack].weight_2[input / 4][output][input % 4];

    if (!used)
        return 0;

    /* nothing may be left */
    return fgetc(file) == EOF;
}

static int read_network(FILE *file, network_t *net)
{
    char magic[8];

    if (!read_bytes(file, magic, sizeof(magic)) || fseek(file, 0, SEEK_SET) != 0)
        return 0;

    net->own = 0;
    return memcmp(magic, OWN_MAGIC, sizeof(magic)) == 0 ? read_own_network(file, net)
                                                        : read_stockfish_network(file, net);
}

int nnue_load(const char *path)
{
    FILE *file = fopen(path, "rb");
    void *memory = NULL;

    if (file == NULL)
        return 1;

    if (posix_memalign(&memory, 64, sizeof(network_t)) != 0)
    {
        fclose(file);
        return 1;
    }

    if (!read_network(file, (network_t *)memory))
    {
        fclose(file);
        free(memory);
        return 1;
    }

    fclose(file);
    free(network);
    network = (network_t *)memory;
    init_bits_set();
    forget_sums();
    return 0;
}

/* number of an input, all squares are seen from the own side (0 is a1 for White and a8 for Black) */
static inline int input_index(int side, int king, int piece, int square)
{
    int flip = side ? 0 : 56;
    int kind = piece % 6, theirs = (piece / 6) != side;

    king ^= flip;
    square ^= flip;

    if (network->own)
    {
        /* the king is always on the files a to d */
        if (king & 4)
        {
            king ^= 7;
            square ^= 7;
        }

        int area = network->layer.king_area[(king >> 3) * 4 + (king & 3)];
        return area * OWN_INPUTS_PER_KING + (kind + 6 * theirs) * 64 + square;
    }

    /* the king is always on the files e to h */
    int file = king & 7, rank = king >> 3;
    if (file < 4)
        square ^= 7;
    else
        file = 7 - file;

    int place = (7 - rank) * 4 + file;
    int plane = (kind == 5) ? 10 : 2 * kind + theirs;

    return place * INPUTS_PER_KING + plane * 64 + square;
}

/* number of pieces that differ from the position of these sums */
static inline int count_changes(const sums_t *sums, const uint64_t bitboards[PIECES])
{
    int changes = 0;

    for (int piece = 0; piece < PIECES; piece++)
        changes += __builtin_popcountll(sums->bitboards[piece] ^ bitboards[piece]);

    return changes;
}

/* target = source with some inputs added and others removed */
static void update_sums(sums_t *target, const sums_t *source, const uint64_t bitboards[PIECES], int side, int king)
{
    const int16_t *added[MAX_CHANGES], *removed[MAX_CHANGES];
    int added_count = 0, removed_count = 0;
    int32_t material[MATERIAL_SUMS];

    memcpy(material, source->material, sizeof(material));

    for (int piece = 0; piece < PIECES; piece++)
    {
        uint64_t before = source->bitboards[piece], now = bitboards[piece];

        for (uint64_t squares = now & ~before; squares; squares &= squares - 1)
        {
            int input = input_index(side, king, piece, __builtin_ctzll(squares));
            added[added_count++] = network->weight[input];
            for (int i = 0; i < MATERIAL_SUMS && !network->own; i++)
                material[i] += network->material_weight[input][i];
        }

        for (uint64_t squares = before & ~now; squares; squares &= squares - 1)
        {
            int input = input_index(side, king, piece, __builtin_ctzll(squares));
            removed[removed_count++] = network->weight[input];
            for (int i = 0; i < MATERIAL_SUMS && !network->own; i++)
                material[i] -= network->material_weight[input][i];
        }
    }

    /* pairs first: nearly every change is a piece that leaves one square and arrives at another */
    const int16_t *from = source->sum;
    int16_t *to = target->sum;
    int done = 0;

    for (; done < added_count && done < removed_count; done++)
    {
        const int16_t *plus = added[done], *minus = removed[done];
        for (int i = 0; i < SUMS; i++)
            to[i] = (int16_t)(from[i] + plus[i] - minus[i]);
        from = to;
    }

    for (int count = done; count < added_count; count++)
    {
        const int16_t *plus = added[count];
        for (int i = 0; i < SUMS; i++)
            to[i] = (int16_t)(from[i] + plus[i]);
        from = to;
    }

    for (int count = done; count < removed_count; count++)
    {
        const int16_t *minus = removed[count];
        for (int i = 0; i < SUMS; i++)
            to[i] = (int16_t)(from[i] - minus[i]);
        from = to;
    }

    if (from != to)
        memcpy(to, from, sizeof(target->sum));

    memcpy(target->material, material, sizeof(material));
    memcpy(target->bitboards, bitboards, sizeof(target->bitboards));
    target->king = king;
}

/* sums of one side for the current position */
static const sums_t *get_sums(const uint64_t bitboards[PIECES], int side, int ply)
{
    int king = __builtin_ctzll(bitboards[side ? 11 : 5]);
    sums_t *target = &line_sums[ply][side];
    const sums_t *best = NULL;
    int fewest = MAX_CHANGES + 1;

    /* the position itself or a sibling, its parent, and the one before */
    for (int back = 0; back <= 2 && back <= ply; back++)
    {
        const sums_t *sums = &line_sums[ply - back][side];
        if (sums->king != king)
            continue;

        int changes = count_changes(sums, bitboards);
        if (changes < fewest)
        {
            fewest = changes;
            best = sums;
        }
        if (changes <= 2)
            break;
    }

    if (fewest == 0)
        return best;

    /* a position with the king on the same square, it can be from anywhere in the search */
    if (fewest > 4)
    {
        sums_t *stored = &king_sums[side][king];
        int changes = count_changes(stored, bitboards);

        if (changes < fewest || best == NULL)
        {
            /* boards that have nothing in common start again from an empty one */
            if (changes > MAX_CHANGES)
            {
                memset(stored, 0, sizeof(*stored));
                memcpy(stored->sum, network->bias, sizeof(network->bias));
            }
            update_sums(stored, stored, bitboards, side, king);
            best = stored;
        }
    }

    if (best->king == king && count_changes(best, bitboards) == 0)
    {
        memcpy(target, best, sizeof(*target));
        return target;
    }

    update_sums(target, best, bitboards, side, king);
    return target;
}

/* The 1024 sums of one side become 512 inputs from 0 to 127. Sums are cut to 0..limit (at most 255, so
   that a product fits into 16 bits without a sign), and products are divided by 2 to the power of shift. */
static inline __attribute__((always_inline))
void multiply_halves(const int16_t *sum, uint8_t *output, const int limit, const int shift)
{
    const int half = SUMS / 2;

#if defined(USE_AVX2)
    const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi16(limit);

    for (int i = 0; i < half; i += 32)
    {
        __m256i a0 = _mm256_load_si256((const __m256i *)(sum + i));
        __m256i a1 = _mm256_load_si256((const __m256i *)(sum + i + 16));
        __m256i b0 = _mm256_load_si256((const __m256i *)(sum + half + i));
        __m256i b1 = _mm256_load_si256((const __m256i *)(sum + half + i + 16));

        a0 = _mm256_max_epi16(_mm256_min_epi16(a0, one), zero);
        a1 = _mm256_max_epi16(_mm256_min_epi16(a1, one), zero);
        b0 = _mm256_max_epi16(_mm256_min_epi16(b0, one), zero);
        b1 = _mm256_max_epi16(_mm256_min_epi16(b1, one), zero);

        __m256i low = _mm256_srli_epi16(_mm256_mullo_epi16(a0, b0), shift);
        __m256i high = _mm256_srli_epi16(_mm256_mullo_epi16(a1, b1), shift);

        /* packing works on both halves of a register alone, so put the parts back in order */
        _mm256_store_si256((__m256i *)(output + i),
                           _mm256_permute4x64_epi64(_mm256_packus_epi16(low, high), 0xD8));
    }
#elif defined(USE_NEON)
    const int16x8_t zero = vdupq_n_s16(0), one = vdupq_n_s16(limit), right = vdupq_n_s16(-shift);

    for (int i = 0; i < half; i += 16)
    {
        int16x8_t a0 = vmaxq_s16(vminq_s16(vld1q_s16(sum + i), one), zero);
        int16x8_t a1 = vmaxq_s16(vminq_s16(vld1q_s16(sum + i + 8), one), zero);
        int16x8_t b0 = vmaxq_s16(vminq_s16(vld1q_s16(sum + half + i), one), zero);
        int16x8_t b1 = vmaxq_s16(vminq_s16(vld1q_s16(sum + half + i + 8), one), zero);

        uint16x8_t low = vshlq_u16(vreinterpretq_u16_s16(vmulq_s16(a0, b0)), right);
        uint16x8_t high = vshlq_u16(vreinterpretq_u16_s16(vmulq_s16(a1, b1)), right);

        vst1q_u8(output + i, vcombine_u8(vmovn_u16(low), vmovn_u16(high)));
    }
#else
    for (int i = 0; i < half; i++)
    {
        int a = sum[i], b = sum[half + i];
        a = a < 0 ? 0 : a > limit ? limit : a;
        b = b < 0 ? 0 : b > limit ? limit : b;
        output[i] = (uint8_t)((a * b) >> shift);
    }
#endif
}

/* bits_set[mask] lists the bits that are set in a mask of 8 bits */
static uint16_t bits_set[256][8];

static void init_bits_set(void)
{
    for (int mask = 0; mask < 256; mask++)
        for (int bit = 0, count = 0; bit < 8; bit++)
            if (mask & (1 << bit))
                bits_set[mask][count++] = (uint16_t)bit;
}

/* Lists the groups that are not zero, returns their number. It has no branches that depend on the
   inputs, because the processor couldn't guess them. "list" needs room for 8 more than it gets. */
static inline int find_groups(const uint8_t *input, int groups, uint16_t *list)
{
    int count = 0;

    for (int first = 0; first < groups; first += 8)
    {
        unsigned mask;

#if defined(USE_AVX2)
        /* no input has its highest bit set, so all groups that aren't zero are positive */
        __m256i eight = _mm256_load_si256((const __m256i *)(input + 4 * first));
        mask = _mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(eight, _mm256_setzero_si256())));
        __m128i numbers = _mm_add_epi16(_mm_loadu_si128((const __m128i *)bits_set[mask]), _mm_set1_epi16(first));
        _mm_storeu_si128((__m128i *)(list + count), numbers);
#elif defined(USE_NEON)
        static const uint16_t bits[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
        uint32x4_t low = vld1q_u32((const uint32_t *)(input + 4 * first));
        uint32x4_t high = vld1q_u32((const uint32_t *)(input + 4 * first + 16));
        uint16x8_t used = vcombine_u16(vmovn_u32(vtstq_u32(low, low)), vmovn_u32(vtstq_u32(high, high)));
        mask = vaddvq_u16(vandq_u16(used, vld1q_u16(bits)));
        vst1q_u16(list + count, vaddq_u16(vld1q_u16(bits_set[mask]), vdupq_n_u16((uint16_t)first)));
#else
        mask = 0;
        for (int i = 0; i < 8; i++)
        {
            const uint8_t *four = input + 4 * (first + i);
            mask |= (unsigned)((four[0] | four[1] | four[2] | four[3]) != 0) << i;
        }
        for (int i = 0; i < 8; i++)
            list[count + i] = (uint16_t)(first + bits_set[mask][i]);
#endif
        count += __builtin_popcount(mask);
    }

    return count;
}

/* output += weights * inputs for "outputs" numbers, most groups of the first layer are zero and skipped.
   Inputs are at most 127, so sums of two products fit into 16 bits. */
static inline void add_products(const uint8_t *input, int groups, const int8_t *weight, int outputs, int32_t *output)
{
    uint16_t list[GROUPS + 8];
    const int used = find_groups(input, groups, list);

#if defined(USE_AVX2)
    const __m256i ones = _mm256_set1_epi16(1);
    const int registers = outputs / 8;
    __m256i total[HIDDEN_2 / 8];

    for (int r = 0; r < registers; r++)
        total[r] = _mm256_load_si256((const __m256i *)output + r);

    for (int count = 0; count < used; count++)
    {
        const int group = list[count];
        int32_t four;
        memcpy(&four, input + 4 * group, sizeof(four));

        const __m256i inputs = _mm256_set1_epi32(four);
        const __m256i *weights = (const __m256i *)(weight + group * outputs * 4);

        for (int r = 0; r < registers; r++)
            total[r] = _mm256_add_epi32(total[r],
                _mm256_madd_epi16(_mm256_maddubs_epi16(inputs, _mm256_load_si256(weights + r)), ones));
    }

    for (int r = 0; r < registers; r++)
        _mm256_store_si256((__m256i *)output + r, total[r]);
#elif defined(USE_NEON)
    const int registers = outputs / 4;
    int32x4_t total[HIDDEN_2 / 4];

    for (int r = 0; r < registers; r++)
        total[r] = vld1q_s32(output + 4 * r);

    for (int count = 0; count < used; count++)
    {
        const int group = list[count];
        int32_t four;
        memcpy(&four, input + 4 * group, sizeof(four));

        const int8x16_t inputs = vreinterpretq_s8_s32(vdupq_n_s32(four));
        const int8_t *weights = weight + group * outputs * 4;

        for (int r = 0; r < registers; r++)
        {
            const int8x16_t w = vld1q_s8(weights + 16 * r);
    #if defined(__ARM_FEATURE_DOTPROD)
            total[r] = vdotq_s32(total[r], inputs, w);
    #else
            const int16x8_t low = vmull_s8(vget_low_s8(inputs), vget_low_s8(w));
            const int16x8_t high = vmull_high_s8(inputs, w);
            total[r] = vpadalq_s16(total[r], vpaddq_s16(low, high));
    #endif
        }
    }

    for (int r = 0; r < registers; r++)
        vst1q_s32(output + 4 * r, total[r]);
#else
    for (int count = 0; count < used; count++)
    {
        const int group = list[count];
        const uint8_t *four = input + 4 * group;
        const int8_t *weights = weight + group * outputs * 4;

        for (int i = 0; i < outputs; i++)
            output[i] += weights[4 * i] * four[0] + weights[4 * i + 1] * four[1] +
                         weights[4 * i + 2] * four[2] + weights[4 * i + 3] * four[3];
    }
#endif
}

static inline int clamp_to_input(int64_t value)
{
    return value < 0 ? 0 : value > 127 ? 127 : (int)value;
}

/* sum of inputs * weights for a network of TOTO with a single layer */
static inline int32_t multiply_layer(const uint8_t *input, const int8_t *weight)
{
#if defined(USE_AVX2)
    const __m256i ones = _mm256_set1_epi16(1);
    __m256i total = _mm256_setzero_si256();

    for (int i = 0; i < SUMS; i += 32)
        total = _mm256_add_epi32(total, _mm256_madd_epi16(
            _mm256_maddubs_epi16(_mm256_load_si256((const __m256i *)(input + i)),
                                 _mm256_load_si256((const __m256i *)(weight + i))), ones));

    __m128i four = _mm_add_epi32(_mm256_castsi256_si128(total), _mm256_extracti128_si256(total, 1));
    four = _mm_add_epi32(four, _mm_shuffle_epi32(four, 0x4E));
    four = _mm_add_epi32(four, _mm_shuffle_epi32(four, 0xB1));
    return _mm_cvtsi128_si32(four);
#elif defined(USE_NEON)
    int32x4_t total = vdupq_n_s32(0);

    for (int i = 0; i < SUMS; i += 16)
    {
        const int8x16_t inputs = vreinterpretq_s8_u8(vld1q_u8(input + i)), w = vld1q_s8(weight + i);
    #if defined(__ARM_FEATURE_DOTPROD)
        total = vdotq_s32(total, inputs, w);
    #else
        total = vpadalq_s16(total, vmull_s8(vget_low_s8(inputs), vget_low_s8(w)));
        total = vpadalq_s16(total, vmull_high_s8(inputs, w));
    #endif
    }

    return vaddvq_s32(total);
#else
    int32_t total = 0;
    for (int i = 0; i < SUMS; i++)
        total += input[i] * weight[i];
    return total;
#endif
}

static inline float cut_to_one(float value)
{
    return value < 0 ? 0 : value > 1 ? 1 : value;
}

/* all layers of TOTO's network, "one" is the size of 1.0 in the first */
static float evaluate_own_layers(const uint8_t *input, int stack, float one)
{
    int32_t sums[HIDDEN_1] ALIGNED = { 0 };
    float hidden[HIDDEN_2] ALIGNED;

    add_products(input, GROUPS, &network->stack[stack].weight_1[0][0][0], HIDDEN_1, sums);
    memcpy(hidden, network->deep[stack].bias_2, sizeof(hidden));

    for (int i = 0; i < HIDDEN_1_USED; i++)
    {
        /* its square and itself */
        const float value = sums[i] / one + network->deep[stack].bias_1[i];
        const float square = cut_to_one(value * value), plain = cut_to_one(value);
        const float *weights = network->deep[stack].weight_2[i];
        const float *weights_plain = network->deep[stack].weight_2[HIDDEN_1_USED + i];

        for (int j = 0; j < HIDDEN_2; j++)
            hidden[j] += square * weights[j] + plain * weights_plain[j];
    }

    float output = network->deep[stack].bias_3 + sums[HIDDEN_1_USED] / one + network->layer.bias[stack];
    for (int j = 0; j < HIDDEN_2; j++)
    {
        const float value = cut_to_one(hidden[j]);
        output += value * value * network->deep[stack].weight_3[j];
    }
    return output;
}

static int evaluate_own_network(const uint64_t bitboards[PIECES], int side, int ply, int pieces)
{
    uint8_t input[SUMS] ALIGNED;

    int stack = (pieces - 2) / 4;
    if (stack >= STACKS)
        stack = STACKS - 1;

    multiply_halves(get_sums(bitboards, side, ply)->sum, input, OWN_ONE, OWN_SHIFT);
    multiply_halves(get_sums(bitboards, side ^ 1, ply)->sum, input + SUMS / 2, OWN_ONE, OWN_SHIFT);

    const float one = (float)OWN_ONE * OWN_ONE / (1 << OWN_SHIFT) * OWN_WEIGHT_ONE;
    float output = network->layers ? evaluate_own_layers(input, stack, one)
                                   : multiply_layer(input, network->layer.weight[stack]) / one + network->layer.bias[stack];

    /* the search uses much less than this, and a bad file must not overflow */
    float score = output * network->layer.scale;
    return score > 30000 ? 30000 : score < -30000 ? -30000 : (int)score;
}

int nnue_evaluate(const uint64_t bitboards[12], int side, int ply)
{
    uint8_t input_1[SUMS] ALIGNED, input_2[HIDDEN_2_INPUTS] ALIGNED = { 0 };
    int32_t hidden_1[HIDDEN_1] ALIGNED, hidden_2[HIDDEN_2] ALIGNED;
    int pieces = 0;

    if (ply < 0 || ply >= MAX_PLIES)
        ply = 0;

    for (int piece = 0; piece < PIECES; piece++)
        pieces += __builtin_popcountll(bitboards[piece]);

    if (network->own)
        return evaluate_own_network(bitboards, side, ply, pieces);

    int stack = (pieces - 1) / 4;
    if (stack >= STACKS)
        stack = STACKS - 1;

    const sums_t *own = get_sums(bitboards, side, ply);
    const sums_t *their = get_sums(bitboards, side ^ 1, ply);

    int material = (own->material[stack] - their->material[stack]) / 2;

    multiply_halves(own->sum, input_1, 127, 7);
    multiply_halves(their->sum, input_1 + SUMS / 2, 127, 7);

    memcpy(hidden_1, network->stack[stack].bias_1, sizeof(hidden_1));
    add_products(input_1, GROUPS, &network->stack[stack].weight_1[0][0][0], HIDDEN_1, hidden_1);

    /* the squares of the first 15 numbers, then the numbers themselves */
    for (int i = 0; i < HIDDEN_1_USED; i++)
    {
        input_2[i] = clamp_to_input((((int64_t)hidden_1[i] * hidden_1[i]) >> (2 * WEIGHT_SHIFT)) / 128);
        input_2[i + HIDDEN_1_USED] = clamp_to_input(hidden_1[i] >> WEIGHT_SHIFT);
    }

    memcpy(hidden_2, network->stack[stack].bias_2, sizeof(hidden_2));
    add_products(input_2, HIDDEN_2_INPUTS / 4, &network->stack[stack].weight_2[0][0][0], HIDDEN_2, hidden_2);

    int32_t output = network->stack[stack].bias_3;
    for (int i = 0; i < HIDDEN_2; i++)
        output += clamp_to_input(hidden_2[i] >> WEIGHT_SHIFT) * network->stack[stack].weight_3[i];

    /* number 16 goes straight to the output */
    output += (int32_t)((int64_t)hidden_1[HIDDEN_1_USED] * (600 * OUTPUT_SCALE) / (127 * (1 << WEIGHT_SHIFT)));

    /* the units of Stockfish are a bit smaller than those of the search */
    return (material + output) / OUTPUT_SCALE * 9 / 10;
}
