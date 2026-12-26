// Runs the engine ("tce") as a separate program and talks UCI with it.
#pragma once

#include "chess.hpp"

#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

// How good a position is, always seen from White's side
struct Score
{
    bool known = false;
    bool mate = false;
    int value = 0; // hundredths of a pawn, or moves until checkmate (negative: Black mates)

    std::string text() const;       // "+0.35", "-1.20", "M3", "-M3"
    int centipawns() const;         // clamped to +-1000, so that lost positions compare sensibly
    double white_share() const;     // 0 = Black wins, 0.5 = equal, 1 = White wins
};

Score score_of_ending(const chess::Game &game, int ply);

struct SearchInfo
{
    Score score;
    int depth = 0;
    unsigned long long nodes = 0;
    long long milliseconds = 0;
    std::vector<std::string> line; // UCI moves
};

// How the computer plays at each level: (what people see, UCI "go" arguments)
struct Level
{
    const char *name;
    const char *limits;
};
extern const std::vector<Level> levels;
constexpr int default_level = 4; // index, shown to people as 5

// How much worse a move made the game: "", "?!", "?" or "??"
std::string move_mark(const Score &before, const Score &after, bool white_moved, bool best_move);

class Engine
{
public:
    // Looks for the engine next to this program. TCE_ENGINE overrides that.
    explicit Engine(const std::string &program_path);
    ~Engine();
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    bool start(std::string *error);
    bool running() const { return pid_ > 0; }
    int output_fd() const { return output_; }

    // Starts a search and drops the one before it, if any
    void search(const chess::Game &game, int ply, const std::string &limits);
    // Ends the search early. finish() still reports its move.
    void stop();
    // Ends the search and never reports it
    void cancel();
    bool searching() const { return searching_; }
    void new_game();

    // Read what the engine said. Call it when output_fd() is readable.
    // The callbacks get only what belongs to the current search.
    void read(const std::function<void(const SearchInfo &)> &progress, const std::function<void(const std::string &)> &finish);

    // Blocking search for the command line tools. False when the engine is gone.
    bool search_and_wait(const chess::Game &game, int ply, const std::string &limits, SearchInfo *info, std::string *best_move,
                         const std::function<void(const SearchInfo &)> &progress = nullptr);

    const std::string &problem() const { return problem_; } // for example a missing network

private:
    void send(const std::string &text);
    void close_all();

    std::string path_;
    pid_t pid_ = -1;
    int input_ = -1;
    int output_ = -1;
    int unfinished_ = 0; // searches whose "bestmove" is still to come
    bool searching_ = false;
    bool white_to_move_ = true;
    std::string buffer_;
    std::string problem_;
};
