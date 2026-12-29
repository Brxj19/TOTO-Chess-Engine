#ifndef SF_NNUE_H
#define SF_NNUE_H

#include <stdint.h>

/* Reads networks of Stockfish 15.1 (architecture "SFNNv5"), those of other versions are refused. */

/* Load a network, returns 0 on success. On failure the network loaded before stays. */
int sf_nnue_load(const char *path);

/* Score for the side to move (0 White, 1 Black) in Stockfish's internal units.
   bitboards: P N B R Q K p n b r q k, a8 the lowest bit and h1 the highest, as in the engine.
   ply: distance from the root of the search. It only helps to find a similar position whose
   sums are known already, the score doesn't depend on it. */
int sf_nnue_evaluate(const uint64_t bitboards[12], int side, int ply);

#endif
