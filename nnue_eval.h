/* NNUE wrapper function headers */

// returns 0 on success, otherwise the previously loaded network stays active
int init_nnue(const char *filename);
int evaluate_nnue(int player, int *pieces, int *squares);
int evaluate_fen_nnue(char *fen);
