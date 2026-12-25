#include "engine.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

const std::vector<Level> levels = {
    {"1  thinks 1 move ahead", "depth 1"},   {"2  thinks 2 moves ahead", "depth 2"},   {"3  thinks 4 moves ahead", "depth 4"},
    {"4  thinks 6 moves ahead", "depth 6"},  {"5  thinks for 0.5 seconds", "movetime 500"},
    {"6  thinks for 2 seconds", "movetime 2000"}, {"7  thinks for 5 seconds", "movetime 5000"},
};

std::string Score::text() const
{
    if (!known) return "-";
    if (!mate && std::abs(value) >= 10000) return value > 0 ? "1-0" : "0-1"; // checkmate is on the board
    char buffer[32];
    if (mate) std::snprintf(buffer, sizeof(buffer), "%sM%d", value < 0 ? "-" : "", std::abs(value));
    else std::snprintf(buffer, sizeof(buffer), "%+.2f", value / 100.0);
    return buffer;
}

int Score::centipawns() const
{
    if (mate) return value < 0 ? -1000 : 1000;
    return std::clamp(value, -1000, 1000);
}

double Score::white_share() const
{
    if (!known) return 0.5;
    if (mate) return value < 0 ? 0.0 : 1.0;
    return 1.0 / (1.0 + std::exp(-value / 250.0));
}

Score score_of_ending(const chess::Game &game, int ply)
{
    Score score;
    const chess::Position &position = game.at(ply);
    if (!position.legal_moves().empty())
    {
        // resigning ends a game but says nothing about the position
        std::string why = game.ending(ply);
        score.known = why.rfind("Draw", 0) == 0 && why != "Draw agreed";
        return score;
    }
    score.known = true;
    if (position.in_check())
    {
        // so far beyond any normal score that it is always shown as winning
        score.value = position.white_to_move ? -10000 : 10000;
    }
    return score;
}

std::string move_mark(const Score &before, const Score &after, bool white_moved, bool best_move)
{
    if (best_move || !before.known || !after.known) return "";
    int loss = before.centipawns() - after.centipawns();
    if (!white_moved) loss = -loss;
    return loss >= 300 ? "??" : loss >= 100 ? "?" : loss >= 50 ? "?!" : "";
}

Engine::Engine(const std::string &program_path)
{
    const char *chosen = std::getenv("TCE_ENGINE");
    if (chosen && *chosen) path_ = chosen;
    else
    {
        size_t slash = program_path.rfind('/');
        path_ = (slash == std::string::npos ? std::string("./") : program_path.substr(0, slash + 1)) + "tce";
    }
}

Engine::~Engine()
{
    if (running()) send("stop\nquit\n");
    close_all();
}

void Engine::close_all()
{
    if (input_ >= 0) close(input_);
    if (output_ >= 0) close(output_);
    input_ = output_ = -1;
    if (pid_ > 0)
    {
        // it normally leaves at once
        int waited = 0;
        for (; waited < 100 && waitpid(pid_, nullptr, WNOHANG) == 0; waited++) usleep(10000);
        if (waited == 100)
        {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
    }
    pid_ = -1;
    unfinished_ = 0;
    searching_ = false;
    buffer_.clear();
}

bool Engine::start(std::string *error)
{
    if (running()) return true;
    if (access(path_.c_str(), X_OK) != 0)
    {
        *error = "can't find the engine at " + path_ + " (run \"make\" first)";
        return false;
    }
    int to_engine[2], from_engine[2];
    if (pipe(to_engine) != 0)
    {
        *error = std::strerror(errno);
        return false;
    }
    if (pipe(from_engine) != 0)
    {
        *error = std::strerror(errno);
        close(to_engine[0]);
        close(to_engine[1]);
        return false;
    }
    signal(SIGPIPE, SIG_IGN); // writing to an engine that crashed must not end this program too

    pid_ = fork();
    if (pid_ < 0)
    {
        *error = std::strerror(errno);
        for (int fd : {to_engine[0], to_engine[1], from_engine[0], from_engine[1]}) close(fd);
        return false;
    }
    if (pid_ == 0)
    {
        dup2(to_engine[0], STDIN_FILENO);
        dup2(from_engine[1], STDOUT_FILENO);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) dup2(null, STDERR_FILENO);
        for (int fd : {to_engine[0], to_engine[1], from_engine[0], from_engine[1]}) close(fd);
        signal(SIGPIPE, SIG_DFL);
        setpgid(0, 0); // Ctrl+C in the terminal is for this program, which then stops the engine
        execl(path_.c_str(), path_.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    close(to_engine[0]);
    close(from_engine[1]);
    input_ = to_engine[1];
    output_ = from_engine[0];
    for (int fd : {input_, output_}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(output_, F_SETFL, fcntl(output_, F_GETFL) | O_NONBLOCK);
    return true;
}

void Engine::send(const std::string &text)
{
    size_t done = 0;
    while (input_ >= 0 && done < text.size())
    {
        ssize_t count = write(input_, text.data() + done, text.size() - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return; // read() notices that the engine is gone
        done += static_cast<size_t>(count);
    }
}

void Engine::search(const chess::Game &game, int ply, const std::string &limits)
{
    if (!running()) return;
    if (unfinished_ > 0) send("stop\n");
    send(game.uci_position(ply) + "\ngo " + limits + "\n");
    unfinished_++;
    searching_ = true;
    white_to_move_ = game.at(ply).white_to_move;
}

void Engine::stop()
{
    if (searching_) send("stop\n");
}

void Engine::cancel()
{
    stop();
    searching_ = false;
}

void Engine::new_game()
{
    cancel();
    send("ucinewgame\n");
}

void Engine::read(const std::function<void(const SearchInfo &)> &progress, const std::function<void(const std::string &)> &finish)
{
    char chunk[4096];
    bool gone = false;
    while (true)
    {
        ssize_t count = ::read(output_, chunk, sizeof(chunk));
        if (count > 0) buffer_.append(chunk, static_cast<size_t>(count));
        else if (count < 0 && errno == EINTR) continue;
        else
        {
            gone = count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
            break;
        }
    }

    size_t end;
    while ((end = buffer_.find('\n')) != std::string::npos)
    {
        std::string line = buffer_.substr(0, end);
        buffer_.erase(0, end + 1);
        std::istringstream words(line);
        std::string word;
        words >> word;

        // answers come in order, so only the last unfinished search is the current one
        if (word == "bestmove")
        {
            std::string move;
            words >> move;
            if (--unfinished_ == 0 && searching_)
            {
                searching_ = false;
                finish(move);
            }
        }
        else if (line.rfind("info string ERROR", 0) == 0) problem_ = line.substr(19);
        else if (line.rfind("info score", 0) == 0 && unfinished_ == 1 && searching_)
        {
            SearchInfo info;
            info.score.known = true;
            while (words >> word)
            {
                if (word == "score")
                {
                    words >> word >> info.score.value;
                    info.score.mate = word == "mate";
                    if (!white_to_move_) info.score.value = -info.score.value;
                }
                else if (word == "depth") words >> info.depth;
                else if (word == "nodes") words >> info.nodes;
                else if (word == "time") words >> info.milliseconds;
                else if (word == "pv")
                    while (words >> word) info.line.push_back(word);
            }
            progress(info);
        }
    }

    if (gone)
    {
        close_all();
        problem_ = "the engine stopped unexpectedly";
    }
}

bool Engine::search_and_wait(const chess::Game &game, int ply, const std::string &limits, SearchInfo *info, std::string *best_move,
                             const std::function<void(const SearchInfo &)> &progress)
{
    *info = SearchInfo();
    search(game, ply, limits);
    while (searching_ && running())
    {
        pollfd ready = {output_, POLLIN, 0};
        if (poll(&ready, 1, -1) < 0) continue;
        read(
            [&](const SearchInfo &news) {
                *info = news;
                if (progress) progress(news);
            },
            [&](const std::string &move) { *best_move = move; });
    }
    return running();
}
