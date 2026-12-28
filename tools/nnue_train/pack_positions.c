/* Turns scored positions into fixed size records, quickly enough for hundreds of millions.
   Built and called by packed_positions.py. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* 0 is an empty square, then white P N B R Q K = 1..6 and black = 7..12 */
#define WHITE_KING 6
#define BLACK_KING 12

static int piece_code(char letter)
{
    const char *letters = "PNBRQKpnbrqk";
    const char *found = letter ? strchr(letters, letter) : NULL;
    return found ? (int)(found - letters) + 1 : 0;
}

/* Reads board and side to move, returns 0 when the text is not a usable position. */
static int read_fen(const char *fen, int length, uint8_t board[64], uint8_t *black_to_move)
{
    int rank = 7, file = 0, i = 0, kings[2] = { 0, 0 }, pieces = 0;

    memset(board, 0, 64);
    for (; i < length && fen[i] != ' '; i++) {
        char c = fen[i];
        if (c == '/') {
            if (file != 8 || rank == 0)
                return 0;
            rank--;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
        } else {
            int code = piece_code(c);
            if (!code || file > 7)
                return 0;
            board[rank * 8 + file++] = (uint8_t)code;
            pieces++;
            kings[0] += code == WHITE_KING;
            kings[1] += code == BLACK_KING;
        }
        if (file > 8)
            return 0;
    }
    if (rank != 0 || file != 8 || i + 1 >= length || kings[0] != 1 || kings[1] != 1 || pieces > 32)
        return 0;
    if (fen[i + 1] != 'w' && fen[i + 1] != 'b')
        return 0;
    *black_to_move = fen[i + 1] == 'b';
    return 1;
}

static int square(const char *text)
{
    int file = text[0] - 'a', rank = text[1] - '1';
    return (file < 0 || file > 7 || rank < 0 || rank > 7) ? -1 : rank * 8 + file;
}

/* The network judges positions in which no exchange is going on. */
static int is_quiet(const uint8_t board[64], const char *line, int length)
{
    int from, to;

    if (length < 4 || (length > 4 && line[4] != ' '))
        return 0; /* no move, or a promotion */
    from = square(line);
    to = square(line + 2);
    if (from < 0 || to < 0 || !board[from])
        return 0;
    if (board[to])
        return 0; /* a capture, or castling written as king takes rook */
    if ((board[from] == 1 || board[from] == 7) && (from & 7) != (to & 7))
        return 0; /* en passant */
    return 1;
}

/* Rows of one position follow each other. The deepest search counts, and its best line.
   scores: from White's view, a mate as a score above all others. Scores beyond max_score become max_score.
   Returns the number of records written: 32 bytes of board, and a score from the side to move. */
int64_t pack_positions(
    int64_t rows,
    const char *fen_text, const int64_t *fen_offsets,
    const char *line_text, const int64_t *line_offsets,
    const int32_t *depths, const int32_t *scores,
    int min_depth, int max_score,
    uint8_t *out_boards, int16_t *out_scores, uint8_t *out_black_to_move)
{
    int64_t written = 0, row = 0;

    while (row < rows) {
        const char *fen = fen_text + fen_offsets[row];
        int length = (int)(fen_offsets[row + 1] - fen_offsets[row]);
        uint8_t board[64], black;
        int64_t end = row + 1, best = -1, first = row;
        int score;

        while (end < rows && fen_offsets[end + 1] - fen_offsets[end] == length &&
               !memcmp(fen_text + fen_offsets[end], fen, (size_t)length))
            end++;
        row = end;
        if (!read_fen(fen, length, board, &black))
            continue;

        for (int64_t i = first; i < end; i++) {
            if (best < 0 || depths[i] > depths[best]) {
                best = i;
            } else if (depths[i] == depths[best] &&
                       (black ? scores[i] < scores[best] : scores[i] > scores[best])) {
                best = i;
            }
        }
        if (depths[best] < min_depth ||
            !is_quiet(board, line_text + line_offsets[best],
                      (int)(line_offsets[best + 1] - line_offsets[best])))
            continue;

        for (int i = 0; i < 32; i++)
            out_boards[written * 32 + i] = (uint8_t)(board[2 * i] | board[2 * i + 1] << 4);
        score = black ? -scores[best] : scores[best];
        if (score > max_score)
            score = max_score;
        if (score < -max_score)
            score = -max_score;
        out_scores[written] = (int16_t)score;
        out_black_to_move[written] = black;
        written++;
    }
    return written;
}
