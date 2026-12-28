// Rules of chess for the "toto" program: legal moves, notation and game files.
// The engine has its own, much faster, move generator. This one only has to be clear.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace chess {

// Squares count from a1 = 0, b1 = 1 up to h8 = 63
inline int file_of(int square) { return square & 7; }
inline int rank_of(int square) { return square >> 3; }
inline int make_square(int file, int rank) { return rank * 8 + file; }
std::string square_name(int square);

struct Move
{
    int from = -1;
    int to = -1;
    char promotion = 0; // 'q', 'r', 'b', 'n' or 0

    bool operator==(const Move &other) const
    {
        return from == other.from && to == other.to && promotion == other.promotion;
    }
};

std::string to_uci(const Move &move);

extern const char *const start_fen;

struct Position
{
    std::array<char, 64> board{}; // FEN letters, 0 for an empty square
    bool white_to_move = true;
    std::string castling;         // subset of "KQkq"
    int en_passant = -1;          // set only when a pawn stands ready to take
    int halfmove_clock = 0;
    int move_number = 1;

    // Returns nothing and explains why in "error" when the text is not a legal position
    static std::optional<Position> from_fen(const std::string &fen, std::string *error = nullptr);
    std::string fen() const;

    bool is_attacked(int square, bool by_white) const;
    int king_square(bool white) const;
    bool in_check() const;

    std::vector<Move> legal_moves() const;
    void play(const Move &move); // the move has to be legal

    // Positions with the same key count as a repetition
    std::string repetition_key() const;
    bool insufficient_material() const;

private:
    std::vector<Move> pseudo_legal_moves() const;
};

std::string to_san(const Position &position, const Move &move);

// Accepts "Nf3", "nf3", "e4", "exd5", "O-O", "0-0", "e8=Q", "e8q", "g1f3" ...
std::optional<Move> parse_move(const Position &position, const std::string &text);

// Turns "e2e4 e7e5" into "e4 e5"; stops at the first move that is not legal
std::string line_to_san(Position position, const std::vector<std::string> &uci_moves, size_t limit);

unsigned long long perft(const Position &position, int depth);

class Game
{
public:
    Game();
    explicit Game(const Position &start);

    std::string white = "White";
    std::string black = "Black";
    std::string result_override; // "1-0", "0-1" or "1/2-1/2" after resigning, or from a file

    int length() const { return static_cast<int>(moves_.size()); }
    const Position &at(int ply) const { return positions_[static_cast<size_t>(ply)]; }
    const Position &last() const { return positions_.back(); }
    const Move &move(int ply) const { return moves_[static_cast<size_t>(ply)]; }
    const std::string &san(int ply) const { return sans_[static_cast<size_t>(ply)]; }

    void play(const Move &move);
    void truncate(int length);

    // Why the game is over at this ply ("White wins by checkmate"), empty while it goes on
    std::string ending(int ply) const;
    std::string result() const; // PGN result, "*" for an unfinished game

    // UCI "position" command for the position after "ply" moves
    std::string uci_position(int ply) const;

    std::string to_pgn() const;
    static std::optional<Game> from_pgn(const std::string &text, std::string *error = nullptr);

private:
    std::vector<Position> positions_;
    std::vector<Move> moves_;
    std::vector<std::string> sans_;
};

} // namespace chess
