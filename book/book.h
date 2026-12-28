// Opening book in the Polyglot format (.bin): the first moves are looked up, not calculated
#ifndef TOTO_BOOK_H
#define TOTO_BOOK_H

#include <stdint.h>

enum { book_white_king_side = 1, book_white_queen_side = 2, book_black_king_side = 4, book_black_queen_side = 8 };

// Loads a book. The one loaded before stays when it fails. Returns the number of entries, 0 on failure.
int book_load(const char *path);

// Number of entries of the loaded book.
int book_size(void);

// Key of a position. The pieces are those of the squares a1, b1, ... h8 as FEN letters, 0 is an empty square.
// The file (0 to 7) of the en passant square is -1 unless a pawn stands ready to capture there.
uint64_t book_key(const char pieces[64], int castling, int en_passant_file, int white_to_move);

// Chooses a move of the book, more often one with a high weight. Writes it like "e2e4" or "e7e8q", castling
// is written as the king moving two squares. The random number can be anything. Returns 0 without a move.
int book_choose(uint64_t key, const char pieces[64], uint64_t random_number, char move[6]);

#endif
