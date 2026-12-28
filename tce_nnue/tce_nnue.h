#ifndef TCE_NNUE_H
#define TCE_NNUE_H

#include <stdint.h>

int tce_nnue_load(const char *path);
void tce_nnue_free(void);

/* Score of a position in centipawns for the side to move (0 White, 1 Black).
   pieces: the squares of P N B R Q K p n b r q k, one bit each, a1 the lowest and h8 the highest. */
int tce_nnue_evaluate_board(const uint64_t pieces[12], int side_to_move, int *out_cp);

/* The same from lists of features, for the check of exported files. */
int tce_nnue_evaluate_sparse(
    const int *white_features,
    int white_count,
    const int *black_features,
    int black_count,
    int side_to_move,
    int *out_cp
);

#endif
