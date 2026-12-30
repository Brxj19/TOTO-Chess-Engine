#ifndef NNUE_H
#define NNUE_H

#include <stdint.h>

/* Reads two kinds of networks and finds out by itself which one a file holds:
   networks of Stockfish 15.1 (architecture "SFNNv5", those of other versions are refused),
   and TOTO's own ones, made by tools/nnue_train/bullet. */

/* Load a network, returns 0 on success. On failure the network loaded before stays. */
int nnue_load(const char *path);

/* Score for the side to move (0 White, 1 Black) in the units of the search, about 240 for a pawn.
   bitboards: P N B R Q K p n b r q k, a8 the lowest bit and h1 the highest, as in the engine.
   ply: distance from the root of the search. It only helps to find a similar position whose
   sums are known already, the score doesn't depend on it. */
int nnue_evaluate(const uint64_t bitboards[12], int side, int ply);

#endif
