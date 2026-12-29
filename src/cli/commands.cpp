#include "commands.hpp"

#include "engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <unistd.h>

namespace {

// a mistake in how the command was typed, as opposed to a failure while running
struct UsageError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

bool colors()
{
    static const bool on = isatty(STDOUT_FILENO) && !std::getenv("NO_COLOR");
    return on;
}

std::string paint(const char *code, const std::string &text)
{
    return colors() ? std::string("\x1b[") + code + "m" + text + "\x1b[0m" : text;
}

// Splits "--name value" options from the other words
class Options
{
public:
    Options(const std::vector<std::string> &arguments, const std::vector<std::string> &flags, const std::vector<std::string> &with_value)
    {
        auto in = [](const std::vector<std::string> &names, const std::string &name) {
            return std::find(names.begin(), names.end(), name) != names.end();
        };
        for (size_t i = 0; i < arguments.size(); i++)
        {
            const std::string &word = arguments[i];
            if (word.rfind("--", 0) != 0) words.push_back(word);
            else if (in(flags, word)) values_.push_back({word, ""});
            else if (!in(with_value, word)) throw UsageError("unknown option " + word);
            else if (i + 1 == arguments.size()) throw UsageError(word + " needs a value");
            else values_.push_back({word, arguments[++i]});
        }
    }

    bool has(const std::string &name) const { return find(name) != nullptr; }
    std::string get(const std::string &name, const std::string &fallback) const { return find(name) ? *find(name) : fallback; }
    double number(const std::string &name, double fallback, double low, double high) const
    {
        const std::string *text = find(name);
        if (!text) return fallback;
        char *end = nullptr;
        double value = std::strtod(text->c_str(), &end);
        if (text->empty() || *end || !(value >= low && value <= high))
        {
            char range[64];
            std::snprintf(range, sizeof(range), " has to be a number from %g to %g", low, high);
            throw UsageError(name + range);
        }
        return value;
    }

    std::vector<std::string> words;

private:
    const std::string *find(const std::string &name) const
    {
        for (const auto &value : values_)
            if (value.first == name) return &value.second;
        return nullptr;
    }
    std::vector<std::pair<std::string, std::string>> values_;
};

std::string joined(const std::vector<std::string> &words)
{
    std::string text;
    for (const std::string &word : words) text += (text.empty() ? "" : " ") + word;
    return text;
}

// "startpos", nothing at all, or a FEN, with or without quotes around it
chess::Position position_from(const std::vector<std::string> &words)
{
    std::string text = joined(words), error;
    auto position = chess::Position::from_fen(text.empty() || text == "startpos" ? chess::start_fen : text, &error);
    if (!position) throw UsageError("bad position: " + error);
    return *position;
}

chess::Game game_from(const std::vector<std::string> &words, const std::string &moves)
{
    chess::Game game(position_from(words));
    std::istringstream list(moves);
    std::string word;
    while (list >> word)
    {
        size_t dot = word.rfind('.');
        if (dot != std::string::npos) word = word.substr(dot + 1);
        if (word.empty()) continue;
        auto move = chess::parse_move(game.last(), word);
        if (!move) throw UsageError("not a legal move: " + word);
        game.play(*move);
    }
    return game;
}

std::string board_text(const chess::Position &position, bool flipped, const chess::Move &last)
{
    static const std::string letters = "KQRBNPkqrbnp";
    static const char *const outlines[] = {"♔", "♕", "♖", "♗", "♘", "♙", "♚", "♛", "♜", "♝", "♞", "♟"};
    std::string text;
    for (int row = 0; row < 8; row++)
    {
        int rank = flipped ? row : 7 - row;
        text += std::string("  ") + static_cast<char>('1' + rank) + " ";
        for (int column = 0; column < 8; column++)
        {
            int file = flipped ? 7 - column : column, square = chess::make_square(file, rank);
            char piece = position.board[static_cast<size_t>(square)];
            size_t index = piece ? letters.find(piece) : 0;
            if (!colors())
            {
                text += piece ? std::string(" ") + outlines[index] : " .";
                continue;
            }
            // solid shapes for both sides: the color tells them apart
            bool light = (file + rank) & 1, moved = square == last.from || square == last.to;
            const char *back = moved ? (light ? "48;5;180" : "48;5;137") : (light ? "48;5;110" : "48;5;67");
            bool white = piece >= 'A' && piece <= 'Z';
            text += std::string("\x1b[") + back + (white ? ";38;5;231" : ";38;5;16") + "m " +
                    (piece ? outlines[6 + index % 6] : " ") + (piece ? "\xEF\xB8\x8E" : "") + " \x1b[0m";
        }
        text += "\n";
    }
    text += "    ";
    for (int column = 0; column < 8; column++)
        text += std::string(" ") + static_cast<char>('a' + (flipped ? 7 - column : column)) + (colors() ? " " : "");
    return text + "\n";
}

std::string move_number(const chess::Position &position)
{
    return std::to_string(position.move_number) + (position.white_to_move ? "." : "...");
}

std::string with_commas(unsigned long long number)
{
    std::string text = std::to_string(number);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(static_cast<size_t>(i), ",");
    return text;
}

void start_engine(Engine &engine)
{
    std::string error;
    if (!engine.start(&error)) throw std::runtime_error(error);
}

void search(Engine &engine, const chess::Game &game, int ply, const std::string &limits, SearchInfo *info, std::string *best,
            const std::function<void(const SearchInfo &)> &progress = nullptr)
{
    if (!engine.search_and_wait(game, ply, limits, info, best, progress)) throw std::runtime_error(engine.problem());
}

void warn_about(const Engine &engine)
{
    if (!engine.problem().empty()) std::cerr << "toto: warning: " << engine.problem() << "\n";
}

std::string milliseconds(double seconds) { return "movetime " + std::to_string(std::max(1L, std::lround(seconds * 1000))); }

// "--depth" and "--time" shared by the commands that think
std::string limits_from(const Options &options, const std::string &fallback)
{
    if (options.has("--depth") && options.has("--time")) throw UsageError("use --depth or --time, not both");
    if (options.has("--depth")) return "depth " + std::to_string(static_cast<int>(options.number("--depth", 1, 1, 64)));
    if (options.has("--time")) return milliseconds(options.number("--time", 1, 0.01, 86400));
    return fallback;
}

int show(const std::vector<std::string> &arguments)
{
    Options options(arguments, {"--flip"}, {"--moves"});
    chess::Game game = game_from(options.words, options.get("--moves", ""));
    const chess::Position &position = game.last();
    std::cout << "\n" << board_text(position, options.has("--flip"), game.length() ? game.move(game.length() - 1) : chess::Move()) << "\n";

    std::string ending = game.ending(game.length());
    if (!ending.empty()) std::cout << "  " << ending << "\n";
    else
    {
        std::vector<std::string> names;
        for (const chess::Move &move : position.legal_moves()) names.push_back(chess::to_san(position, move));
        std::sort(names.begin(), names.end());
        std::cout << "  " << (position.white_to_move ? "White" : "Black") << " to move" << (position.in_check() ? ", in check" : "") << "\n"
                  << "  " << names.size() << " legal moves: " << joined(names) << "\n";
    }
    std::cout << "  FEN: " << position.fen() << "\n";
    return 0;
}

int analyse(const std::string &program, const std::vector<std::string> &arguments)
{
    Options options(arguments, {"--best"}, {"--moves", "--time", "--depth"});
    chess::Game game = game_from(options.words, options.get("--moves", ""));
    std::string limits = limits_from(options, "movetime 2000");
    std::string ending = game.ending(game.length());
    if (!ending.empty()) throw std::runtime_error("the game is over: " + ending);

    Engine engine(program);
    start_engine(engine);
    SearchInfo info;
    std::string best;
    bool only_move = options.has("--best");
    const chess::Position &position = game.last();
    auto print = [&](const SearchInfo &news) {
        if (only_move) return;
        char numbers[96];
        std::snprintf(numbers, sizeof(numbers), "%5d  %7s  %7.2fs  %13s  ", news.depth, news.score.text().c_str(),
                      static_cast<double>(news.milliseconds) / 1000, with_commas(news.nodes).c_str());
        std::cout << numbers << chess::line_to_san(position, news.line, 8) << std::endl;
    };
    if (!only_move)
        std::cout << "\n" << board_text(position, false, game.length() ? game.move(game.length() - 1) : chess::Move()) << "\n"
                  << paint("2", "depth    score      time      positions  best line") << "\n";
    search(engine, game, game.length(), limits, &info, &best, print);
    warn_about(engine);
    auto move = chess::parse_move(position, best);
    if (!move) throw std::runtime_error("the engine gave no legal move");
    if (only_move) std::cout << best << "\n";
    else
        std::cout << "\nBest move: " << paint("1;32", chess::to_san(position, *move)) << "   score " << info.score.text()
                  << paint("2", "  (+ is good for White)") << "\n";
    return 0;
}

// False when the file can't be read
bool read_file(const std::string &path, std::string *text)
{
    std::ifstream file(path, std::ios::binary);
    std::ostringstream content;
    if (!file || !(content << file.rdbuf())) return false;
    *text = content.str();
    return true;
}

int review(const std::string &program, const std::vector<std::string> &arguments)
{
    Options options(arguments, {}, {"--time", "--depth"});
    if (options.words.size() != 1) throw UsageError("review needs one PGN file");
    std::string limits = limits_from(options, "movetime 300"), text, error;
    if (!read_file(options.words[0], &text)) throw std::runtime_error("can't read " + options.words[0]);
    auto game = chess::Game::from_pgn(text, &error);
    if (!game) throw std::runtime_error(options.words[0] + ": " + error);
    if (game->length() == 0) throw std::runtime_error("the game has no moves");

    Engine engine(program);
    start_engine(engine);
    std::cout << paint("1", game->white + " - " + game->black) << "  " << game->result() << "\n\n";
    Score before;
    std::string best;
    int counts[2][3] = {};
    for (int ply = 0; ply <= game->length(); ply++)
    {
        // the score of a position also judges the move that led to it
        Score score = score_of_ending(*game, ply);
        std::string next_best;
        if (!score.known && !game->at(ply).legal_moves().empty())
        {
            SearchInfo info;
            search(engine, *game, ply, limits, &info, &next_best);
            score = info.score;
        }
        if (ply > 0)
        {
            const chess::Position &position = game->at(ply - 1);
            std::string mark = move_mark(before, score, position.white_to_move, chess::to_uci(game->move(ply - 1)) == best);
            char line[64];
            std::snprintf(line, sizeof(line), "%6s %-10s", move_number(position).c_str(), (game->san(ply - 1) + mark).c_str());
            std::cout << (mark.empty() ? line : paint(mark == "?!" ? "33" : "1;31", line)) << " " << score.text();
            if (!mark.empty())
            {
                counts[position.white_to_move ? 0 : 1][mark == "??" ? 2 : mark == "?" ? 1 : 0]++;
                if (auto better = chess::parse_move(position, best)) std::cout << paint("2", "   better: " + chess::to_san(position, *better));
            }
            std::cout << std::endl;
        }
        before = score;
        best = next_best;
    }
    warn_about(engine);
    std::cout << "\n             inaccuracies  mistakes  blunders\n";
    for (int side : {0, 1})
        std::printf("%-12s %12d %9d %9d\n", side ? "Black" : "White", counts[side][0], counts[side][1], counts[side][2]);
    return 0;
}

int bench(const std::string &program, const std::vector<std::string> &arguments)
{
    Options options(arguments, {}, {"--depth"});
    std::string limits = "depth " + std::to_string(static_cast<int>(options.number("--depth", 9, 1, 64)));
    const char *const positions[] = {
        chess::start_fen,
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r1bq1rk1/ppp2ppp/2np1n2/2b1p3/2B1P3/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 0 7",
    };
    Engine engine(program);
    start_engine(engine);
    unsigned long long nodes = 0;
    auto start = std::chrono::steady_clock::now();
    for (const char *fen : positions)
    {
        SearchInfo info;
        std::string best;
        engine.new_game();
        search(engine, chess::Game(*chess::Position::from_fen(fen)), 0, limits, &info, &best);
        nodes += info.nodes;
    }
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    warn_about(engine);
    std::printf("%s positions in %.2f seconds, %s per second\n", with_commas(nodes).c_str(), seconds,
                with_commas(static_cast<unsigned long long>(static_cast<double>(nodes) / std::max(seconds, 0.001))).c_str());
    return 0;
}

int count_moves(const std::vector<std::string> &arguments)
{
    Options options(arguments, {}, {});
    if (options.words.empty()) throw UsageError("perft needs a depth");
    int depth = std::atoi(options.words[0].c_str());
    if (depth < 1 || depth > 10) throw UsageError("the depth has to be from 1 to 10");
    std::cout << chess::perft(position_from({options.words.begin() + 1, options.words.end()}), depth) << "\n";
    return 0;
}

const char *const play_help =
    "  e4, Nf3, O-O, g1f3   play a move        undo         take your last move back\n"
    "  hint                 ask for a move     flip         turn the board around\n"
    "  board                show the board     moves        list the game so far\n"
    "  fen                  print position     save FILE    save the game as PGN\n"
    "  resign               give up            quit         leave\n";

int play(const std::string &program, const std::vector<std::string> &arguments)
{
    Options options(arguments, {"--white", "--black", "--random"}, {"--level", "--time", "--depth", "--fen"});
    if (options.has("--white") + options.has("--black") + options.has("--random") > 1)
        throw UsageError("choose one of --white, --black and --random");
    if (options.has("--level") && (options.has("--time") || options.has("--depth"))) throw UsageError("use --level, --time or --depth, not several");
    size_t level = static_cast<size_t>(options.number("--level", default_level + 1, 1, static_cast<double>(levels.size()))) - 1;
    std::string limits = limits_from(options, levels[level].limits);
    bool human_white = options.has("--random") ? std::random_device{}() % 2 == 0 : !options.has("--black");
    bool flipped = !human_white;

    chess::Game game(position_from({options.get("--fen", "startpos")}));
    (human_white ? game.white : game.black) = "You";
    (human_white ? game.black : game.white) = "TOTO";
    Engine engine(program);
    start_engine(engine);

    auto draw = [&] {
        std::cout << "\n" << board_text(game.last(), flipped, game.length() ? game.move(game.length() - 1) : chess::Move()) << "\n" << std::flush;
    };
    std::cout << "You play " << (human_white ? "White" : "Black") << ". Type a move such as e4 or Nf3, or \"help\".\n";
    draw();

    bool announced = false;
    while (true)
    {
        std::string ending = game.ending(game.length());
        if (!ending.empty() && !announced) std::cout << paint("1", ending + ".") << " You can still undo, save FILE or quit.\n";
        announced = !ending.empty();

        if (ending.empty() && game.last().white_to_move != human_white)
        {
            std::cout << paint("2", "TOTO is thinking...") << (colors() ? "\r" : "\n") << std::flush;
            SearchInfo info;
            std::string best;
            search(engine, game, game.length(), "game " + limits, &info, &best);
            warn_about(engine);
            auto move = chess::parse_move(game.last(), best);
            if (!move) throw std::runtime_error("the engine gave no legal move");
            std::string number = move_number(game.last());
            game.play(*move);
            std::cout << "TOTO plays " << number << " " << paint("1;32", game.san(game.length() - 1)) << "   (score " << info.score.text() << ")\n";
            draw();
            continue;
        }

        std::cout << (ending.empty() ? move_number(game.last()) + " your move" : std::string("toto")) << "> " << std::flush;
        std::string line, word, rest;
        if (!std::getline(std::cin, line))
        {
            std::cout << "\n";
            return 0;
        }
        std::istringstream words(line);
        words >> word;
        std::getline(words >> std::ws, rest);
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back()))) rest.pop_back();

        if (word.empty()) continue;
        if (word == "quit" || word == "exit" || word == "q") return 0;
        if (word == "help" || word == "?") std::cout << play_help;
        else if (word == "board") draw();
        else if (word == "fen") std::cout << game.last().fen() << "\n";
        else if (word == "flip")
        {
            flipped = !flipped;
            draw();
        }
        else if (word == "moves")
        {
            for (int i = 0; i < game.length(); i++)
                std::cout << (i == 0 || game.at(i).white_to_move ? move_number(game.at(i)) + " " : "") << game.san(i) << " ";
            std::cout << "\n";
        }
        else if (word == "undo")
        {
            // back to the last position where it was your turn
            int target = game.length() - 1;
            while (target >= 0 && game.at(target).white_to_move != human_white) target--;
            if (target < 0) std::cout << "There is nothing to take back.\n";
            else
            {
                game.truncate(target);
                draw();
            }
        }
        else if (word == "save")
        {
            if (rest.empty()) std::cout << "Give a file name, for example: save game.pgn\n";
            else if (access(rest.c_str(), F_OK) == 0) std::cout << rest << " already exists, choose another name.\n";
            else
            {
                std::ofstream file(rest);
                file << game.to_pgn();
                file.close();
                std::cout << (file ? "Saved to " : "Could not write ") << rest << "\n";
            }
        }
        else if (!ending.empty()) std::cout << "The game is over. You can undo, save FILE or quit.\n";
        else if (word == "resign") game.result_override = human_white ? "0-1" : "1-0";
        else if (word == "hint")
        {
            SearchInfo info;
            std::string best;
            search(engine, game, game.length(), "movetime 1000", &info, &best);
            if (auto move = chess::parse_move(game.last(), best))
                std::cout << "Try " << paint("1;36", chess::to_san(game.last(), *move)) << "   (score " << info.score.text() << ")\n";
        }
        else if (auto move = chess::parse_move(game.last(), line))
        {
            game.play(*move);
            draw();
        }
        else std::cout << "\"" << line << "\" is not a legal move here. Type \"help\" for the commands.\n";
    }
}

} // namespace

void print_help()
{
    std::cout << "TOTO chess\n\n"
                 "  toto play                play a game\n"
                 "      --black, --random    choose your side (White by default)\n"
                 "      --level N            strength from 1 to " << levels.size() << " (default " << default_level + 1 << ")\n"
                 "      --time S, --depth N  or set the thinking time in seconds, or the depth\n"
                 "      --fen \"FEN\"          start from a position\n"
                 "  toto analyse [FEN]       find the best move\n"
                 "      --moves \"e4 e5\"      play these moves first\n"
                 "      --time S, --depth N  how long to think (default 2 seconds)\n"
                 "      --best               print only the move, for scripts\n"
                 "  toto review FILE.pgn     find the mistakes in a game\n"
                 "      --time S, --depth N  effort for each move (default 0.3 seconds)\n"
                 "  toto show [FEN]          draw a position and list its legal moves\n"
                 "      --moves \"e4 e5\", --flip\n"
                 "  toto bench [--depth N]   measure the speed of the engine\n"
                 "  toto perft N [FEN]       count positions, to test the rules\n"
                 "  toto version             show the version and its commit\n\n"
                 "The engine itself is \"tce\". Chess apps that speak UCI use that program.\n"
                 "Tempo is such an app, for the desktop and the terminal: https://github.com/Brxj19/Tempo\n";
}

int run_command(const std::string &program, const std::string &name, const std::vector<std::string> &arguments)
{
    try
    {
        if (std::find(arguments.begin(), arguments.end(), "--help") != arguments.end())
        {
            print_help();
            return 0;
        }
        if (name == "play") return play(program, arguments);
        if (name == "analyse" || name == "analyze") return analyse(program, arguments);
        if (name == "review") return review(program, arguments);
        if (name == "show") return show(arguments);
        if (name == "bench") return bench(program, arguments);
        if (name == "perft") return count_moves(arguments);
        throw UsageError("unknown command " + name);
    }
    catch (const UsageError &error)
    {
        std::cerr << "toto: " << error.what() << "\nRun \"toto help\" to see the commands.\n";
        return 2;
    }
    catch (const std::exception &error)
    {
        std::cerr << "toto: " << error.what() << "\n";
        return 1;
    }
}
