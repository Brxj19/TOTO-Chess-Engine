#ifndef TCE_NNUE_H
#define TCE_NNUE_H

int tce_nnue_load(const char *path);
void tce_nnue_free(void);

/* Whether the loaded network wants the kings among the features. */
int tce_nnue_wants_kings(void);

int tce_nnue_evaluate_sparse(
    const int *white_features,
    int white_count,
    const int *black_features,
    int black_count,
    int side_to_move,
    int *out_cp
);

#endif
