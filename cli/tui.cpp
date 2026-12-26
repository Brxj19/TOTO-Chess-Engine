#include "tui.hpp"

#include "commands.hpp"
#include "engine.hpp"
#include "terminal.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <unistd.h>

namespace {

using Clock = std::chrono::steady_clock;

struct Theme
{
    const char *name;
    Color bar, side, stage, card, popup, field, picked;
    Color text, soft, faint, line;
    Color accent, on_accent, green, red, yellow, cyan;
    Color light_square, dark_square, white_piece, black_piece;
};

const Theme themes[] = {
    {"Tokyo Night", rgb(0x13141c), rgb(0x16161e), rgb(0x1a1b26), rgb(0x24283b), rgb(0x1f2335), rgb(0x13141c), rgb(0x33395a),
     rgb(0xc0caf5), rgb(0x9099bf), rgb(0x5d668c), rgb(0x2c3047), rgb(0x7aa2f7), rgb(0x13141c), rgb(0x9ece6a), rgb(0xf7768e),
     rgb(0xe0af68), rgb(0x7dcfff), rgb(0x8d9cc9), rgb(0x59689c), rgb(0xffffff), rgb(0x0c0d14)},
    {"Catppuccin Mocha", rgb(0x11111b), rgb(0x181825), rgb(0x1e1e2e), rgb(0x313244), rgb(0x24243a), rgb(0x11111b), rgb(0x45475a),
     rgb(0xcdd6f4), rgb(0xa6adc8), rgb(0x6c7086), rgb(0x313244), rgb(0xcba6f7), rgb(0x11111b), rgb(0xa6e3a1), rgb(0xf38ba8),
     rgb(0xf9e2af), rgb(0x89dceb), rgb(0xb4a3cc), rgb(0x7a6a96), rgb(0xffffff), rgb(0x11111b)},
    {"Walnut", rgb(0x17120e), rgb(0x1d1712), rgb(0x231c16), rgb(0x35291f), rgb(0x2b221a), rgb(0x17120e), rgb(0x4a3829),
     rgb(0xeadfce), rgb(0xb9a78f), rgb(0x7f6f5c), rgb(0x3a2d22), rgb(0xe0a458), rgb(0x17120e), rgb(0xa3be6c), rgb(0xe5735c),
     rgb(0xe9c46a), rgb(0x8ecae6), rgb(0xd9b98c), rgb(0x9c6f47), rgb(0xffffff), rgb(0x120c08)},
};

const char *const pictures_advice = "For smooth pieces, turn on terminal.integrated.enableImages in VS Code and open a new terminal.";

const char *const solid_pieces = "kqrbnp";
std::string solid(char piece)
{
    static const char *const shapes[] = {"♚", "♛", "♜", "♝", "♞", "♟"};
    return shapes[std::string(solid_pieces).find(static_cast<char>(std::tolower(static_cast<unsigned char>(piece))))];
}

bool is_white(char piece) { return piece >= 'A' && piece <= 'Z'; }

enum class Human { white, black, both };

// Everything that "undo" brings back
struct State
{
    chess::Game game;
    int view = 0; // the board shows the position after this many moves
    Human human = Human::white;
    std::vector<Score> scores{1};      // for each position
    std::vector<std::string> bests{1}; // the engine's move in each position, from a review
    std::vector<std::string> marks;    // for each move: "?!", "?" or "??"
    bool unsaved = false;
};

class App
{
public:
    App(const std::string &program_path) : engine_(program_path) { make_commands(); }

    bool open_file(const std::string &path, std::string *error);
    int run();

private:
    enum class Tab { play, analysis };
    enum class Popup { none, palette, help, new_game, input, promotion };
    enum class Input { move, position, open, save };
    enum class Job { none, reply, analyse, hint, review };

    struct Command
    {
        std::string name, key_name;
        std::vector<uint32_t> keys;
        bool ctrl;
        std::function<void()> run;
        const char *hint = nullptr; // short name in the bottom bar, if it is shown there
    };
    struct Button
    {
        Area area;
        std::function<void()> run;
    };

    // state changes
    void checkpoint();
    void replace_game(const chess::Game &game, Human human);
    void make_move(const chess::Move &move);
    void try_square(int square);
    void undo();
    void go_to(int ply);
    void set_tab(Tab tab);
    void start_review();
    void change_level(int by);
    void resign();
    void ask_quit();
    void say(const std::string &text, bool error = false, double seconds = 4);
    bool humans_turn() const;
    bool computer_plays() const { return state_.human != Human::both; }

    // engine
    void direct_engine();
    void engine_news();
    void engine_finished(const std::string &best);

    // input
    void make_commands();
    void run_command(size_t index);
    void handle(const Event &event);
    void handle_key(const Event &event);
    void handle_popup_key(const Event &event);
    void open_input(Input kind);
    void submit_input();
    void open_new_game();
    void start_new_game();
    void change_new_game_row(int by);
    std::vector<size_t> found_commands() const;

    // drawing
    void draw();
    void draw_top();
    void draw_bottom();
    Area square_size(int width, int height) const;
    void draw_tile(Area cell, char piece);
    void draw_board(Area area);
    void draw_player(int x, int y, int width, bool white);
    void draw_moves(Area area);
    void draw_engine(Area area);
    void draw_graph(Area area);
    void draw_popup();
    void draw_message();
    Area popup_frame(int width, int height, const std::string &title);
    void draw_field(Area area, const std::string &text);
    int button(int x, int y, const std::string &label, bool strong, std::function<void()> run);
    bool hovered(Area area) const { return area.has(mouse_x_, mouse_y_); }
    std::string status() const;
    Score shown_score() const;
    const Theme &theme() const { return themes[theme_]; }

    Engine engine_;
    Screen screen_;
    State state_;
    std::vector<State> history_;
    std::vector<Command> commands_;
    std::vector<Button> buttons_;
    size_t theme_ = 0;
    bool running_ = true;

    Tab tab_ = Tab::play;
    size_t level_ = default_level;
    bool flipped_ = false;
    bool sidebar_ = true;
    bool pictures_ = true;             // wanted, if the terminal can show them
    bool pictures_possible_ = false;
    bool pictures_turned_off_ = false; // by a setting of the terminal
    int cursor_ = chess::make_square(4, 1);
    bool cursor_shown_ = false;
    int selected_ = -1;
    int mouse_x_ = -1, mouse_y_ = -1;

    Job job_ = Job::none;
    int job_ply_ = 0;
    std::string job_limits_;
    SearchInfo info_;
    int info_ply_ = -1;
    bool engine_failed_ = false;
    bool hint_wanted_ = false;
    std::string hint_; // UCI move
    int review_ply_ = -1;

    Popup popup_ = Popup::none;
    Input input_ = Input::move;
    std::string typed_, input_error_;
    bool overwrite_ = false;
    size_t picked_ = 0;
    std::vector<chess::Move> promotions_;
    int new_side_ = 0, new_start_ = 0;

    std::string message_;
    bool message_is_error_ = false;
    Clock::time_point message_end_;
    bool quit_asked_ = false;
    int spinner_ = 0;
};

// ---------------------------------------------------------------- state changes

void App::say(const std::string &text, bool error, double seconds)
{
    message_ = text;
    message_is_error_ = error;
    message_end_ = Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000));
}

void App::checkpoint()
{
    history_.push_back(state_);
    if (history_.size() > 500) history_.erase(history_.begin());
    selected_ = -1;
    hint_.clear();
    hint_wanted_ = false;
    review_ply_ = -1;
    info_ply_ = -1;
    job_ply_ = -1; // whatever the engine is doing now is about the old game
}

void App::replace_game(const chess::Game &game, Human human)
{
    checkpoint();
    state_ = State();
    state_.game = game;
    state_.human = human;
    state_.scores.resize(static_cast<size_t>(game.length()) + 1);
    state_.bests.resize(static_cast<size_t>(game.length()) + 1);
    state_.marks.resize(static_cast<size_t>(game.length()));
    engine_failed_ = false;
    engine_.new_game();
}

bool App::open_file(const std::string &path, std::string *error)
{
    std::string text;
    if (!read_file(path, &text))
    {
        *error = "can't read " + path;
        return false;
    }
    auto game = chess::Game::from_pgn(text, error);
    if (!game) return false;
    replace_game(*game, Human::both);
    tab_ = Tab::analysis;
    flipped_ = false;
    return true;
}

bool App::humans_turn() const
{
    const chess::Position &position = state_.game.at(state_.view);
    if (!state_.game.ending(state_.view).empty()) return false;
    if (tab_ == Tab::analysis) return true;
    return state_.view == state_.game.length() &&
           (state_.human == Human::both || (state_.human == Human::white) == position.white_to_move);
}

void App::make_move(const chess::Move &move)
{
    // the same move again only steps forward in the game
    if (state_.view < state_.game.length() && state_.game.move(state_.view) == move)
    {
        go_to(state_.view + 1);
        return;
    }
    checkpoint();
    if (state_.view < state_.game.length()) say("The later moves were replaced. Press u to get them back.");
    size_t length = static_cast<size_t>(state_.view);
    state_.game.truncate(state_.view);
    state_.game.play(move);
    state_.view++;
    state_.unsaved = true;
    state_.marks.resize(length);
    state_.marks.emplace_back();
    state_.scores.resize(length + 1);
    state_.scores.push_back(score_of_ending(state_.game, state_.view));
    state_.bests.resize(length + 1);
    state_.bests.emplace_back();
}

void App::try_square(int square)
{
    const chess::Position &position = state_.game.at(state_.view);
    if (!humans_turn())
    {
        if (tab_ == Tab::play && state_.view < state_.game.length()) say("This is an earlier position. Press End to go back to the game.");
        return;
    }
    char piece = position.board[static_cast<size_t>(square)];
    if (piece && is_white(piece) == position.white_to_move)
    {
        selected_ = selected_ == square ? -1 : square;
        return;
    }
    if (selected_ < 0) return;
    std::vector<chess::Move> fitting;
    for (const chess::Move &move : position.legal_moves())
        if (move.from == selected_ && move.to == square) fitting.push_back(move);
    if (fitting.empty())
    {
        selected_ = -1;
        return;
    }
    if (fitting.size() == 1) return make_move(fitting[0]);
    promotions_ = fitting;
    popup_ = Popup::promotion;
    picked_ = 0;
}

void App::undo()
{
    if (history_.empty()) return say("There is nothing to undo.");
    bool new_game = state_.game.length() == 0;
    do
    {
        bool same_game = state_.game.length() > 0;
        state_ = history_.back();
        history_.pop_back();
        if (!same_game || state_.game.length() == 0) break;
        // against the computer, take back its move and yours
    } while (tab_ == Tab::play && !history_.empty() && !humans_turn() && state_.game.ending(state_.view).empty());
    if (new_game) say("The game before is back.");
    selected_ = -1;
    hint_.clear();
    hint_wanted_ = false;
    review_ply_ = -1;
    info_ply_ = -1;
    job_ply_ = -1;
}

void App::go_to(int ply)
{
    ply = std::clamp(ply, 0, state_.game.length());
    if (ply == state_.view) return;
    state_.view = ply;
    selected_ = -1;
    hint_.clear();
    hint_wanted_ = false;
}

void App::set_tab(Tab tab)
{
    tab_ = tab;
    selected_ = -1;
    engine_failed_ = false;
    if (tab == Tab::play) state_.view = state_.game.length();
}

void App::start_review()
{
    if (state_.game.length() == 0) return say("There are no moves to review yet.");
    engine_failed_ = false;
    review_ply_ = 0;
    job_ply_ = -1;
}

void App::change_level(int by)
{
    level_ = static_cast<size_t>(std::clamp(static_cast<int>(level_) + by, 0, static_cast<int>(levels.size()) - 1));
    say(std::string("Level ") + levels[level_].name);
}

void App::resign()
{
    if (tab_ != Tab::play || !computer_plays() || !state_.game.ending(state_.game.length()).empty())
        return say("You can resign only in a running game against TOTO.");
    checkpoint();
    state_.game.result_override = state_.human == Human::white ? "0-1" : "1-0";
    state_.view = state_.game.length();
}

void App::ask_quit()
{
    if (!state_.unsaved || quit_asked_)
    {
        running_ = false;
        return;
    }
    quit_asked_ = true;
    say("This game is not saved. Press q again to quit, or s to save it.");
}

// ---------------------------------------------------------------- engine

// Compares what the engine should be doing with what it does
void App::direct_engine()
{
    Job job = Job::none;
    int ply = state_.view;
    std::string limits;
    const chess::Game &game = state_.game;

    // positions without a move need no search in a review
    while (review_ply_ >= 0)
    {
        size_t index = static_cast<size_t>(review_ply_);
        Score ending = score_of_ending(game, review_ply_);
        if (!ending.known && !game.at(review_ply_).legal_moves().empty()) break;
        state_.scores[index] = ending;
        state_.bests[index].clear();
        if (index > 0)
            state_.marks[index - 1] = move_mark(state_.scores[index - 1], ending, game.at(review_ply_ - 1).white_to_move,
                                                state_.bests[index - 1] == chess::to_uci(game.move(review_ply_ - 1)));
        review_ply_ = review_ply_ < game.length() ? review_ply_ + 1 : -1;
        if (review_ply_ < 0) say("The review is done. Marked moves show what was better.");
    }

    if (review_ply_ >= 0)
    {
        job = Job::review;
        ply = review_ply_;
        limits = "movetime 250";
    }
    else if (hint_wanted_ && game.ending(ply).empty())
    {
        job = Job::hint;
        limits = "movetime 1000";
    }
    else if (tab_ == Tab::analysis && game.at(ply).legal_moves().size() > 0)
    {
        job = Job::analyse;
        limits = "infinite";
    }
    else if (tab_ == Tab::play && computer_plays() && game.ending(game.length()).empty() &&
             game.last().white_to_move != (state_.human == Human::white))
    {
        job = Job::reply;
        ply = game.length();
        limits = levels[level_].limits;
    }
    if (engine_failed_)
    {
        job = Job::none;
        review_ply_ = -1;
        hint_wanted_ = false;
    }

    if (job == job_ && (job == Job::none || (ply == job_ply_ && limits == job_limits_))) return;
    engine_.cancel();
    job_ = job;
    job_ply_ = ply;
    job_limits_ = limits;
    if (job == Job::none) return;

    std::string error;
    if (!engine_.start(&error))
    {
        engine_failed_ = true;
        job_ = Job::none;
        review_ply_ = -1;
        hint_wanted_ = false;
        say(error, true, 10);
        return;
    }
    info_ = SearchInfo();
    info_ply_ = ply;
    engine_.search(game, ply, limits);
}

void App::engine_news()
{
    std::string known_problem = engine_.problem();
    engine_.read(
        [&](const SearchInfo &info) {
            info_ = info;
            state_.scores[static_cast<size_t>(job_ply_)] = info.score;
        },
        [&](const std::string &best) { engine_finished(best); });
    if (!engine_.problem().empty() && engine_.problem() != known_problem) say(engine_.problem(), true, 10);
    if (!engine_.running() && job_ != Job::none)
    {
        engine_failed_ = true;
        say("The engine stopped unexpectedly. Press 1 or 2 to start it again.", true, 10);
    }
}

void App::engine_finished(const std::string &best)
{
    Job job = job_;
    job_ = Job::none;
    if (job == Job::hint)
    {
        hint_wanted_ = false;
        hint_ = best;
    }
    else if (job == Job::reply)
    {
        auto move = chess::parse_move(state_.game.last(), best);
        if (!move)
        {
            engine_failed_ = true;
            return say("The engine gave no legal move.", true);
        }
        bool follow = state_.view == state_.game.length();
        int view = state_.view;
        SearchInfo info = info_;
        state_.view = state_.game.length();
        make_move(*move);
        if (!follow) state_.view = view;
        info_ = info;
        info_ply_ = state_.game.length() - 1;
    }
    else if (job == Job::review && review_ply_ >= 0)
    {
        size_t index = static_cast<size_t>(review_ply_);
        state_.bests[index] = best;
        if (index > 0)
            state_.marks[index - 1] = move_mark(state_.scores[index - 1], state_.scores[index], state_.game.at(review_ply_ - 1).white_to_move,
                                                state_.bests[index - 1] == chess::to_uci(state_.game.move(review_ply_ - 1)));
        if (review_ply_ < state_.game.length()) review_ply_++;
        else
        {
            review_ply_ = -1;
            say("The review is done. Marked moves show what was better.");
        }
    }
}

// ---------------------------------------------------------------- input

void App::make_commands()
{
    auto add = [&](const std::string &name, const std::string &key_name, std::vector<uint32_t> keys, std::function<void()> run,
                   const char *hint = nullptr, bool ctrl = false) { commands_.push_back({name, key_name, std::move(keys), ctrl, std::move(run), hint}); };

    add("New game", "n", {'n'}, [this] { open_new_game(); }, "New");
    add("Type a move", "m", {'m'}, [this] { open_input(Input::move); }, "Move");
    add("Undo", "u", {'u'}, [this] { undo(); }, "Undo");
    add("Show a hint", "h", {'h'}, [this] {
        if (!humans_turn()) return say("A hint is there for your own move.");
        engine_failed_ = false;
        hint_wanted_ = true;
    }, "Hint");
    add("Review the game and mark mistakes", "v", {'v'}, [this] { start_review(); }, "Review");
    add("Turn the board around", "f", {'f'}, [this] { flipped_ = !flipped_; }, "Flip");
    add("Previous move", "[", {'[', ','}, [this] { go_to(state_.view - 1); });
    add("Next move", "]", {']', '.'}, [this] { go_to(state_.view + 1); });
    add("Go to the start", "Home", {key_home}, [this] { go_to(0); });
    add("Go to the last move", "End", {key_end}, [this] { go_to(state_.game.length()); });
    add("Play against TOTO", "1", {'1'}, [this] { set_tab(Tab::play); });
    add("Analyse", "2", {'2'}, [this] { set_tab(Tab::analysis); });
    add("Switch between play and analysis", "Tab", {key_tab, key_back_tab}, [this] { set_tab(tab_ == Tab::play ? Tab::analysis : Tab::play); });
    add("Stronger computer", "+", {'+', '='}, [this] { change_level(1); });
    add("Weaker computer", "-", {'-'}, [this] { change_level(-1); });
    add("Resign", "R", {'R'}, [this] { resign(); });
    add("Save the game (PGN)", "s", {'s'}, [this] { open_input(Input::save); }, "Save");
    add("Open a game (PGN)", "o", {'o'}, [this] { open_input(Input::open); }, "Open");
    add("Set up a position (FEN)", "p", {'p'}, [this] { open_input(Input::position); });
    add("Show the position as FEN", "F", {'F'}, [this] { say(state_.game.at(state_.view).fen(), false, 20); });
    add("Next color theme", "t", {'t'}, [this] {
        theme_ = (theme_ + 1) % (sizeof(themes) / sizeof(themes[0]));
        say(std::string("Theme: ") + theme().name);
    });
    add("Pieces as pictures or characters", "b", {'b'}, [this] {
        if (pictures_turned_off_) return say(pictures_advice, false, 12);
        if (!pictures_possible_) return say("This terminal can't show pictures. iTerm2, Ghostty, kitty, WezTerm and VS Code can.", false, 8);
        pictures_ = !pictures_;
    });
    add("Show or hide the sidebar", "Ctrl+B", {'b'}, [this] { sidebar_ = !sidebar_; }, nullptr, true);
    add("All commands", "Ctrl+P", {'p'}, [this] {
        popup_ = Popup::palette;
        typed_.clear();
        picked_ = 0;
    }, "Commands", true);
    add("Help", "?", {'?'}, [this] { popup_ = Popup::help; }, "Help");
    add("Quit", "q", {'q'}, [this] { ask_quit(); }, "Quit");
}

void App::run_command(size_t index)
{
    popup_ = Popup::none;
    commands_[index].run();
}

std::vector<size_t> App::found_commands() const
{
    auto lowered = [](std::string text) {
        for (char &c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    std::string wanted = lowered(typed_);
    std::vector<size_t> starts, contains;
    for (size_t i = 0; i < commands_.size(); i++)
    {
        size_t at = lowered(commands_[i].name).find(wanted);
        if (at == 0) starts.push_back(i);
        else if (at != std::string::npos) contains.push_back(i);
    }
    starts.insert(starts.end(), contains.begin(), contains.end());
    return starts;
}

void App::open_input(Input kind)
{
    if (kind == Input::move && !humans_turn())
        return say(state_.game.ending(state_.view).empty() ? "It is not your move." : "The game is over. Press n for a new one.");
    popup_ = Popup::input;
    input_ = kind;
    typed_.clear();
    input_error_.clear();
    overwrite_ = false;
    if (kind == Input::save)
    {
        char name[64];
        std::time_t now = std::time(nullptr);
        std::strftime(name, sizeof(name), "toto-%Y-%m-%d-%H%M.pgn", std::localtime(&now));
        typed_ = name;
    }
}

void App::submit_input()
{
    while (!typed_.empty() && typed_.back() == ' ') typed_.pop_back();
    if (typed_.empty())
    {
        popup_ = Popup::none;
        return;
    }
    std::string path = typed_;
    const char *home = std::getenv("HOME");
    if (home && path.rfind("~/", 0) == 0) path = home + path.substr(1);

    if (input_ == Input::move)
    {
        auto move = humans_turn() ? chess::parse_move(state_.game.at(state_.view), typed_) : std::nullopt;
        if (!move)
        {
            input_error_ = "That is not a legal move here";
            return;
        }
        popup_ = Popup::none;
        make_move(*move);
    }
    else if (input_ == Input::position)
    {
        auto position = chess::Position::from_fen(typed_, &input_error_);
        if (!position) return;
        popup_ = Popup::none;
        replace_game(chess::Game(*position), Human::both);
        tab_ = Tab::analysis;
        say("To play from here, press n and choose \"this position\".");
    }
    else if (input_ == Input::open)
    {
        if (!open_file(path, &input_error_)) return;
        popup_ = Popup::none;
        say("Opened " + typed_ + ". Press v to find the mistakes.");
    }
    else
    {
        if (access(path.c_str(), F_OK) == 0 && !overwrite_)
        {
            overwrite_ = true;
            input_error_ = "This file exists. Press Enter again to replace it";
            return;
        }
        std::ofstream file(path);
        file << state_.game.to_pgn();
        file.close();
        if (!file)
        {
            input_error_ = "This file can't be written";
            return;
        }
        popup_ = Popup::none;
        state_.unsaved = false;
        say("Saved to " + typed_);
    }
}

void App::open_new_game()
{
    popup_ = Popup::new_game;
    picked_ = 0;
    new_start_ = 0;
}

void App::change_new_game_row(int by)
{
    if (picked_ == 0) new_side_ = (new_side_ + by + 4) % 4;
    else if (picked_ == 1) level_ = static_cast<size_t>(std::clamp(static_cast<int>(level_) + by, 0, static_cast<int>(levels.size()) - 1));
    else if (picked_ == 2) new_start_ = 1 - new_start_;
}

void App::start_new_game()
{
    popup_ = Popup::none;
    chess::Game game = new_start_ ? chess::Game(state_.game.at(state_.view)) : chess::Game();
    bool white = new_side_ == 2 ? std::random_device{}() % 2 == 0 : new_side_ != 1;
    Human human = new_side_ == 3 ? Human::both : white ? Human::white : Human::black;
    if (human != Human::both)
    {
        game.white = white ? "You" : "TOTO";
        game.black = white ? "TOTO" : "You";
    }
    replace_game(game, human);
    tab_ = Tab::play;
    flipped_ = human == Human::black;
    cursor_ = chess::make_square(4, flipped_ ? 6 : 1);
}

void App::handle(const Event &event)
{
    switch (event.kind)
    {
        case Event::hang_up: running_ = false; break;
        case Event::resize:       // run() asks for the size every time
        case Event::kitty_images: // and for images
        case Event::abilities:
        case Event::cell_size:
            break;
        case Event::paste:
            if (popup_ == Popup::input || popup_ == Popup::palette)
            {
                for (char c : event.text)
                    if (static_cast<unsigned char>(c) >= 32 && c != 127) typed_ += c;
                overwrite_ = false;
                picked_ = 0;
            }
            break;
        case Event::move:
            mouse_x_ = event.x;
            mouse_y_ = event.y;
            break;
        case Event::wheel:
            if (popup_ == Popup::none) go_to(state_.view + event.direction);
            else if (popup_ == Popup::palette)
            {
                Event key;
                key.code = event.direction < 0 ? key_up : key_down;
                handle_popup_key(key);
            }
            break;
        case Event::click:
            mouse_x_ = event.x;
            mouse_y_ = event.y;
            cursor_shown_ = false;
            // the last one drawn is on top
            for (size_t i = buttons_.size(); i-- > 0;)
                if (buttons_[i].area.has(event.x, event.y))
                {
                    auto run = buttons_[i].run; // drawing again would destroy it
                    run();
                    break;
                }
            break;
        case Event::key:
            if (event.code != 'q') quit_asked_ = false;
            if (event.ctrl && event.code == 'c')
            {
                if (popup_ != Popup::none) popup_ = Popup::none;
                else ask_quit();
            }
            else if (popup_ != Popup::none) handle_popup_key(event);
            else handle_key(event);
            break;
    }
}

void App::handle_key(const Event &event)
{
    int files = 0, ranks = 0;
    switch (event.code)
    {
        case key_left: files = -1; break;
        case key_right: files = 1; break;
        case key_up: ranks = 1; break;
        case key_down: ranks = -1; break;
        case key_page_up: return go_to(state_.view - 10);
        case key_page_down: return go_to(state_.view + 10);
        case key_enter:
        case ' ':
            cursor_shown_ = true;
            return try_square(cursor_);
        case key_escape:
            if (review_ply_ >= 0) say("The review was stopped.");
            review_ply_ = -1;
            selected_ = -1;
            hint_.clear();
            hint_wanted_ = false;
            return;
        case '/':
            for (size_t i = 0; i < commands_.size(); i++)
                if (commands_[i].name == "All commands") return run_command(i);
            return;
        default: break;
    }
    if (files || ranks)
    {
        // the first press only shows where the cursor is
        if (cursor_shown_)
        {
            int turn = flipped_ ? -1 : 1;
            cursor_ = chess::make_square(std::clamp(chess::file_of(cursor_) + files * turn, 0, 7),
                                         std::clamp(chess::rank_of(cursor_) + ranks * turn, 0, 7));
        }
        cursor_shown_ = true;
        return;
    }
    for (size_t i = 0; i < commands_.size(); i++)
        for (uint32_t key : commands_[i].keys)
            if (key == event.code && commands_[i].ctrl == event.ctrl) return run_command(i);
}

void App::handle_popup_key(const Event &event)
{
    if (event.code == key_escape)
    {
        popup_ = Popup::none;
        return;
    }
    bool typing = popup_ == Popup::input || popup_ == Popup::palette;
    if (typing)
    {
        bool changed = true;
        if (event.code == key_backspace)
        {
            while (!typed_.empty() && (typed_.back() & 0xC0) == 0x80) typed_.pop_back();
            if (!typed_.empty()) typed_.pop_back();
        }
        else if (event.ctrl && event.code == 'u') typed_.clear();
        else if (!event.ctrl && event.code >= 32 && event.code < 127) typed_ += static_cast<char>(event.code);
        else if (!event.ctrl && event.code >= 0xA0 && event.code < 0x800)
        {
            typed_ += static_cast<char>(0xC0 | (event.code >> 6));
            typed_ += static_cast<char>(0x80 | (event.code & 0x3F));
        }
        else changed = false;
        if (changed)
        {
            picked_ = 0;
            overwrite_ = false;
            input_error_.clear();
            return;
        }
    }

    size_t count = popup_ == Popup::palette ? found_commands().size() : popup_ == Popup::new_game ? 4 : popup_ == Popup::promotion ? promotions_.size() : 0;
    bool back = event.code == key_up || event.code == key_back_tab || (popup_ == Popup::promotion && event.code == key_left);
    bool forward = event.code == key_down || event.code == key_tab || (popup_ == Popup::promotion && event.code == key_right);
    if (count && back) picked_ = (picked_ + count - 1) % count;
    else if (count && forward) picked_ = (picked_ + 1) % count;
    else if (popup_ == Popup::help) popup_ = Popup::none;
    else if (popup_ == Popup::new_game)
    {
        if (event.code == key_left || event.code == key_right || event.code == ' ') change_new_game_row(event.code == key_left ? -1 : 1);
        else if (event.code == key_enter) start_new_game();
    }
    else if (popup_ == Popup::promotion)
    {
        for (size_t i = 0; i < promotions_.size(); i++)
            if (event.code == static_cast<uint32_t>(promotions_[i].promotion) || (event.code == key_enter && i == picked_))
            {
                popup_ = Popup::none;
                return make_move(promotions_[i]);
            }
    }
    else if (event.code == key_enter && popup_ == Popup::input) submit_input();
    else if (event.code == key_enter && popup_ == Popup::palette)
    {
        auto found = found_commands();
        if (!found.empty()) run_command(found[picked_]);
    }
}

// ---------------------------------------------------------------- drawing

int App::button(int x, int y, const std::string &label, bool strong, std::function<void()> run)
{
    Area area = {x, y, Screen::columns(label) + 2, 1};
    bool hot = hovered(area);
    Color back = strong ? theme().accent : theme().card;
    if (hot) back = mix(back, rgb(0xffffff), 0.12);
    screen_.fill(area, back);
    screen_.write(x + 1, y, label, strong ? theme().on_accent : theme().text, strong);
    buttons_.push_back({area, std::move(run)});
    return area.right();
}

void App::draw_top()
{
    int width = screen_.width();
    screen_.fill({0, 0, width, 1}, theme().bar);
    screen_.write(1, 0, "♞", theme().accent);
    screen_.write(3, 0, "TOTO", theme().text, true);
    int x = button(9, 0, "1 Play", tab_ == Tab::play, [this] { set_tab(Tab::play); });
    x = button(x + 1, 0, "2 Analysis", tab_ == Tab::analysis, [this] { set_tab(Tab::analysis); });

    std::string level = "Level " + std::to_string(level_ + 1);
    int right = width - Screen::columns(level) - 3;
    if (tab_ == Tab::play && computer_plays() && right > x)
    {
        button(right, 0, level, false, [this] {
            level_ = (level_ + 1) % levels.size();
            change_level(0);
        });
        right -= 2;
    }
    else right = width - 1;
    std::string title = state_.game.white + " - " + state_.game.black + (state_.unsaved ? " (not saved)" : "");
    int space = right - x - 3;
    if (space > 12)
    {
        int columns = std::min(space, Screen::columns(title));
        screen_.write(right - columns, 0, title, theme().soft, false, columns);
    }
}

void App::draw_bottom()
{
    int y = screen_.height() - 1, x = 1;
    screen_.fill({0, y, screen_.width(), 1}, theme().bar);
    // help and all commands have to fit even in a narrow window
    std::vector<size_t> shown, last;
    for (size_t i = 0; i < commands_.size(); i++)
        if (commands_[i].hint) (commands_[i].name == "All commands" || commands_[i].name == "Help" ? last : shown).push_back(i);
    auto columns = [&](size_t i) { return Screen::columns(commands_[i].key_name) + Screen::columns(commands_[i].hint) + 3; };
    int reserved = 0;
    for (size_t i : last) reserved += columns(i);
    while (!shown.empty())
    {
        int total = reserved;
        for (size_t i : shown) total += columns(i);
        if (total <= screen_.width()) break;
        shown.pop_back();
    }
    shown.insert(shown.end(), last.begin(), last.end());
    for (size_t i : shown)
    {
        Area area = {x - 1, y, columns(i), 1};
        if (hovered(area)) screen_.fill(area, theme().card);
        screen_.write(x, y, commands_[i].key_name, theme().accent, true);
        screen_.write(x + Screen::columns(commands_[i].key_name) + 1, y, commands_[i].hint, theme().soft);
        buttons_.push_back({area, [this, i] { run_command(i); }});
        x += columns(i);
    }
}

Score App::shown_score() const
{
    // the last known one while a new position has none yet
    for (int ply = state_.view; ply >= 0; ply--)
        if (state_.scores[static_cast<size_t>(ply)].known) return state_.scores[static_cast<size_t>(ply)];
    return Score();
}

std::string App::status() const
{
    static const char *const wheel[] = {"◐", "◓", "◑", "◒"};
    std::string ending = state_.game.ending(state_.view);
    if (!ending.empty()) return ending;
    const chess::Position &position = state_.game.at(state_.view);
    std::string side = position.white_to_move ? "White" : "Black";
    std::string check = position.in_check() ? ", check!" : "";
    if (state_.view > 0)
    {
        size_t made = static_cast<size_t>(state_.view) - 1;
        const std::string &mark = state_.marks[made];
        if (!mark.empty())
            if (auto better = chess::parse_move(state_.game.at(state_.view - 1), state_.bests[made]))
                return state_.game.san(state_.view - 1) + (mark == "??" ? " was a blunder" : mark == "?" ? " was a mistake" : " was inaccurate") +
                       ", better was " + chess::to_san(state_.game.at(state_.view - 1), *better);
    }
    if (hint_wanted_) return std::string(wheel[spinner_ % 4]) + " Looking for a hint";
    if (!hint_.empty())
        if (auto move = chess::parse_move(position, hint_)) return "Hint: " + chess::to_san(position, *move);
    if (state_.view < state_.game.length()) return "Move " + std::to_string(state_.view) + " of " + std::to_string(state_.game.length()) + ", " + side + " to move";
    if (tab_ == Tab::play && computer_plays())
    {
        if (humans_turn()) return "Your move" + check;
        return engine_failed_ ? "The engine is not running" : std::string(wheel[spinner_ % 4]) + " TOTO is thinking";
    }
    return side + " to move" + check;
}

void App::draw_player(int x, int y, int width, bool white)
{
    const chess::Position &position = state_.game.at(state_.view);
    bool turn = position.white_to_move == white && state_.game.ending(state_.view).empty();
    screen_.write(x, y, turn ? "●" : "○", turn ? theme().green : theme().faint);
    std::string name = white ? state_.game.white : state_.game.black;
    int name_width = std::min(Screen::columns(name), width / 2);
    screen_.write(x + 2, y, name, turn ? theme().text : theme().soft, turn, name_width);

    // what this side is ahead by, piece by piece
    static const int worth[] = {0, 9, 5, 3, 3, 1};
    int balance = 0;
    std::string extra;
    for (size_t type = 1; type < 6; type++)
    {
        char small = solid_pieces[type], big = static_cast<char>(std::toupper(small));
        auto count = [&](char piece) { return static_cast<int>(std::count(position.board.begin(), position.board.end(), piece)); };
        int difference = (count(big) - count(small)) * (white ? 1 : -1);
        balance += difference * worth[type];
        for (int i = 0; i < difference; i++) extra += solid(small);
    }
    if (balance > 0) extra += " +" + std::to_string(balance);
    int at = x + 4 + name_width;
    screen_.write(at, y, extra, theme().faint, false, x + width - at);
}

// Squares as large as the space allows, about as high as wide
Area App::square_size(int width, int height) const
{
    static const Area sizes[] = {{0, 0, 11, 5}, {0, 0, 9, 4}, {0, 0, 7, 3}, {0, 0, 5, 2}, {0, 0, 4, 2}, {0, 0, 3, 1}};
    for (const Area &size : sizes)
    {
        // a character can't stand in the middle of four rows
        if (size.h == 4 && !(pictures_ && pictures_possible_)) continue;
        if (size.w * 8 + 7 <= width && size.h * 8 + 4 <= height) return size;
    }
    return sizes[5];
}

// A piece without pictures: its character on a white or black tile. Some terminals change the color of
// characters that are hard to read, so a white piece on a light square could turn black without the tile.
void App::draw_tile(Area cell, char piece)
{
    Color tile = is_white(piece) ? theme().white_piece : theme().black_piece;
    Color ink = is_white(piece) ? theme().black_piece : theme().white_piece;
    int x = cell.x + (cell.w - 1) / 2, y = cell.y + (cell.h - 1) / 2;
    int reach = cell.w >= 11 ? 3 : cell.w >= 7 ? 2 : cell.w >= 5 ? 1 : 0;
    if (reach == 3) screen_.fill({x - 3, y - 1, 7, 3}, tile);
    else screen_.fill({x - reach, y, reach * 2 + 1, 1}, tile);
    if (reach == 2)
    {
        screen_.write(x - 2, y - 1, "▄▄▄▄▄", tile);
        screen_.write(x - 2, y + 1, "▀▀▀▀▀", tile);
    }
    screen_.write(x, y, solid(piece), ink, true);
}

void App::draw_board(Area area)
{
    const chess::Position &position = state_.game.at(state_.view);
    Area size = square_size(area.w, area.h);
    int width = size.w * 8, height = size.h * 8;
    int left = area.x + (area.w - width - 5) / 2 + 5, top = area.y + (area.h - height - 4) / 2 + 2;

    std::string text = status();
    bool important = !state_.game.ending(state_.view).empty() || position.in_check();
    screen_.write(left, top - 2, text, important ? theme().yellow : theme().text, true, area.right() - left);
    draw_player(left, top - 1, width, flipped_);
    draw_player(left, top + height + 1, width, !flipped_);

    // evaluation bar, in half rows
    double share = shown_score().white_share();
    int white_halves = static_cast<int>(share * height * 2 + 0.5);
    Color white_side = rgb(0xe8e8ee), black_side = mix(theme().card, rgb(0x000000), 0.2);
    for (int row = 0; row < height; row++)
    {
        int from_white = flipped_ ? row : height - 1 - row;
        bool near = white_halves > from_white * 2, far = white_halves > from_white * 2 + 1;
        Area cell = {left - 5, top + row, 2, 1};
        screen_.fill(cell, near && far ? white_side : black_side);
        if (near && !far) screen_.write(cell.x, cell.y, flipped_ ? "▀▀" : "▄▄", white_side);
    }

    std::vector<int> targets;
    if (selected_ >= 0)
        for (const chess::Move &move : position.legal_moves())
            if (move.from == selected_) targets.push_back(move.to);
    int checked = position.in_check() ? position.king_square(position.white_to_move) : -1;
    std::string advice = hint_;
    if (advice.empty() && tab_ == Tab::analysis && info_ply_ == state_.view && !info_.line.empty()) advice = info_.line[0];

    for (int row = 0; row < 8; row++)
    {
        int rank = flipped_ ? row : 7 - row;
        screen_.write(left - 2, top + row * size.h + (size.h - 1) / 2, std::string(1, static_cast<char>('1' + rank)), theme().soft);
        for (int column = 0; column < 8; column++)
        {
            int file = flipped_ ? 7 - column : column, square = chess::make_square(file, rank);
            Area cell = {left + column * size.w, top + row * size.h, size.w, size.h};
            char piece = position.board[static_cast<size_t>(square)];
            Color back = (file + rank) & 1 ? theme().light_square : theme().dark_square;
            if (state_.view > 0 && (state_.game.move(state_.view - 1).from == square || state_.game.move(state_.view - 1).to == square))
                back = mix(back, theme().yellow, 0.45);
            if (!advice.empty() && (advice.substr(0, 2) == chess::square_name(square) || advice.substr(2, 2) == chess::square_name(square)))
                back = mix(back, theme().green, 0.5);
            if (square == checked) back = mix(back, theme().red, 0.75);
            if (square == selected_) back = mix(back, theme().accent, 0.8);
            bool target = std::find(targets.begin(), targets.end(), square) != targets.end();
            if (target && piece) back = mix(back, theme().red, 0.5);
            if (popup_ == Popup::none && hovered(cell)) back = mix(back, rgb(0xffffff), 0.12);
            screen_.fill(cell, back);

            int middle_x = cell.x + (size.w - 1) / 2, middle_y = cell.y + (size.h - 1) / 2;
            if (piece && pictures_ && pictures_possible_ && size.h >= 2)
            {
                // an image may hide the frame of the cursor, so the square shows it as well
                if (cursor_shown_ && square == cursor_) back = mix(back, theme().on_accent, 0.35);
                screen_.fill(cell, back);
                screen_.place_piece(cell, piece, back);
            }
            else if (piece) draw_tile(cell, piece);
            else if (target) screen_.write(middle_x, middle_y, "●", mix(back, theme().black_piece, 0.6));

            if (cursor_shown_ && square == cursor_)
            {
                Color frame = theme().on_accent;
                if (size.h >= 3)
                {
                    screen_.write(cell.x, cell.y, "┏", frame, true);
                    screen_.write(cell.right() - 1, cell.y, "┓", frame, true);
                    screen_.write(cell.x, cell.bottom() - 1, "┗", frame, true);
                    screen_.write(cell.right() - 1, cell.bottom() - 1, "┛", frame, true);
                }
                else
                {
                    screen_.write(cell.x, middle_y, "[", frame, true);
                    screen_.write(cell.right() - 1, middle_y, "]", frame, true);
                }
            }
            buttons_.push_back({cell, [this, square] {
                                    cursor_ = square;
                                    try_square(square);
                                }});
        }
    }
    for (int column = 0; column < 8; column++)
        screen_.write(left + column * size.w + (size.w - 1) / 2, top + height, std::string(1, static_cast<char>('a' + (flipped_ ? 7 - column : column))), theme().soft);
}

void App::draw_moves(Area area)
{
    screen_.write(area.x + 1, area.y, "MOVES", theme().faint, true);
    std::string count = std::to_string(state_.view) + "/" + std::to_string(state_.game.length());
    screen_.write(area.right() - 1 - Screen::columns(count), area.y, count, theme().faint);
    if (state_.game.length() == 0)
    {
        screen_.write(area.x + 1, area.y + 2, "Click a piece and a square,", theme().soft, false, area.w - 2);
        screen_.write(area.x + 1, area.y + 3, "or press m to type a move.", theme().soft, false, area.w - 2);
        return;
    }

    // Black may move first in a position that was set up
    int offset = state_.game.at(0).white_to_move ? 0 : 1;
    int rows = (state_.game.length() + offset + 1) / 2, room = area.h - 1;
    int current = std::max(0, state_.view - 1 + offset) / 2;
    int first = std::clamp(current - room / 2, 0, std::max(0, rows - room));
    int column = (area.w - 6) / 2;
    for (int row = first; row < std::min(rows, first + room); row++)
    {
        int y = area.y + 1 + row - first;
        std::string number = std::to_string(state_.game.at(0).move_number + row) + ".";
        screen_.write(area.x + 5 - static_cast<int>(number.size()), y, number, theme().faint);
        for (int side : {0, 1})
        {
            int ply = row * 2 + side - offset;
            if (ply < 0 || ply >= state_.game.length()) continue;
            const std::string &mark = state_.marks[static_cast<size_t>(ply)];
            Area cell = {area.x + 6 + side * column, y, column - (side ? 1 : 0), 1};
            bool current_move = ply == state_.view - 1;
            if (current_move) screen_.fill(cell, theme().picked);
            else if (hovered(cell)) screen_.fill(cell, theme().card);
            Color color = mark == "??" ? theme().red : mark == "?" ? theme().yellow : mark == "?!" ? theme().cyan : current_move ? theme().text : theme().soft;
            screen_.write(cell.x + 1, y, state_.game.san(ply) + mark, color, current_move, cell.w - 1);
            buttons_.push_back({cell, [this, ply] { go_to(ply + 1); }});
        }
    }
}

void App::draw_engine(Area area)
{
    int x = area.x + 1, width = area.w - 2;
    screen_.write(x, area.y, "ENGINE", theme().faint, true);
    bool busy = job_ == Job::review || job_ == Job::analyse || job_ == Job::reply;
    std::string state = engine_failed_ ? "not running" : job_ == Job::review ? "reviewing " + std::to_string(review_ply_) + "/" + std::to_string(state_.game.length())
                        : job_ == Job::analyse ? "analysing" : job_ == Job::none ? "idle" : "thinking";
    screen_.write(area.right() - 1 - Screen::columns(state), area.y, state, engine_failed_ ? theme().red : busy ? theme().green : theme().faint);

    Score score = shown_score();
    std::string meaning = !score.known ? "" : score.mate ? (score.value > 0 ? "White mates" : "Black mates")
                          : score.value > 60 ? "White is better" : score.value < -60 ? "Black is better" : "About equal";
    if (!score.mate && std::abs(score.value) > 300) meaning = score.value > 0 ? "White is winning" : "Black is winning";
    if (std::abs(score.value) >= 10000) meaning = "Checkmate";
    screen_.write(x, area.y + 1, score.text(), theme().text, true);
    screen_.write(x + 8, area.y + 1, meaning, theme().soft, false, width - 8);

    if (info_ply_ < 0 || info_.depth == 0) return;
    char numbers[64];
    double seconds = static_cast<double>(std::max(1LL, info_.milliseconds)) / 1000;
    std::snprintf(numbers, sizeof(numbers), "depth %d  %.1f million/s", info_.depth, static_cast<double>(info_.nodes) / seconds / 1e6);
    screen_.write(x, area.y + 2, numbers, theme().faint, false, width);
    if (tab_ == Tab::play)
    {
        screen_.write(x, area.y + 3, "Its plan is hidden in games.", theme().faint, false, width);
        return;
    }
    if (job_ != Job::analyse) return;

    // the best line, broken between moves
    std::string line = chess::line_to_san(state_.game.at(info_ply_), info_.line, 16), row;
    int y = area.y + 3;
    for (size_t at = 0; at < line.size() && y < area.bottom();)
    {
        size_t end = std::min(line.find(' ', at), line.size());
        std::string word = line.substr(at, end - at);
        if (static_cast<int>(row.size() + word.size()) + 1 > width)
        {
            screen_.write(x, y++, row, theme().text);
            row.clear();
        }
        row += (row.empty() ? "" : " ") + word;
        at = end + 1;
    }
    if (y < area.bottom()) screen_.write(x, y, row, theme().text);
}

void App::draw_graph(Area area)
{
    screen_.write(area.x + 1, area.y, "GAME", theme().faint, true);
    static const char *const bars[] = {" ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
    int width = area.w - 2, height = area.h - 1, positions = state_.game.length() + 1;
    Area box = {area.x + 1, area.y + 1, width, height};
    screen_.fill(box, theme().field);
    Score score; // positions without one show the last known one
    int next = 0;
    for (int column = 0; column < width; column++)
    {
        // short games get wide columns, and the empty part shows how the game fills up
        int ply = positions <= 20 ? column * 20 / width : column * positions / width;
        if (ply >= positions) break;
        for (; next <= ply; next++)
            if (state_.scores[static_cast<size_t>(next)].known) score = state_.scores[static_cast<size_t>(next)];
        bool here = ply == state_.view;
        if (here) screen_.fill({box.x + column, box.y, 1, height}, theme().picked);
        if (score.known)
        {
            int filled = static_cast<int>(score.white_share() * height * 8 + 0.5);
            for (int row = 0; row < height; row++)
                screen_.write(box.x + column, box.bottom() - 1 - row, bars[std::clamp(filled - row * 8, 0, 8)], here ? theme().accent : theme().soft);
        }
        buttons_.push_back({{box.x + column, box.y, 1, height}, [this, ply] { go_to(ply); }});
    }
}

Area App::popup_frame(int width, int height, const std::string &title)
{
    screen_.tint({0, 0, screen_.width(), screen_.height()}, rgb(0x05060c), 0.5);
    buttons_.clear();
    buttons_.push_back({{0, 0, screen_.width(), screen_.height()}, [this] { popup_ = Popup::none; }});
    width = std::min(width, screen_.width());
    height = std::min(height, screen_.height());
    Area area = {(screen_.width() - width) / 2, std::max(0, (screen_.height() - height) / 3), width, height};
    screen_.remove_pieces(area);
    screen_.fill(area, theme().popup);
    screen_.outline(area, theme().accent);
    screen_.write(area.x + 2, area.y, " " + title + " ", theme().accent, true);
    buttons_.push_back({area, [] {}}); // clicks inside don't close it
    return area;
}

void App::draw_field(Area area, const std::string &text)
{
    screen_.fill(area, theme().field);
    // the end of a long text is where the typing happens
    std::string shown = text;
    while (Screen::columns(shown) > area.w - 3)
    {
        shown.erase(0, 1);
        while (!shown.empty() && (shown[0] & 0xC0) == 0x80) shown.erase(0, 1);
    }
    screen_.write(area.x + 1, area.y, shown, theme().text);
    screen_.write(area.x + 1 + Screen::columns(shown), area.y, "█", theme().accent);
}

void App::draw_popup()
{
    if (popup_ == Popup::palette)
    {
        auto found = found_commands();
        int rows = std::min(14, screen_.height() - 6);
        Area area = popup_frame(56, rows + 4, "Commands");
        draw_field({area.x + 2, area.y + 1, area.w - 4, 1}, typed_);
        if (found.empty()) screen_.write(area.x + 3, area.y + 3, "No command has this name", theme().soft);
        int first = std::max(0, static_cast<int>(picked_) - rows + 1);
        for (int row = 0; row < rows && first + row < static_cast<int>(found.size()); row++)
        {
            size_t index = static_cast<size_t>(first + row);
            const Command &command = commands_[found[index]];
            Area line = {area.x + 1, area.y + 3 + row, area.w - 2, 1};
            if (index == picked_) screen_.fill(line, theme().picked);
            else if (hovered(line)) screen_.fill(line, theme().card);
            screen_.write(line.x + 2, line.y, command.name, theme().text, index == picked_);
            screen_.write(line.right() - 2 - Screen::columns(command.key_name), line.y, command.key_name, theme().accent);
            buttons_.push_back({line, [this, i = found[index]] { run_command(i); }});
        }
    }
    else if (popup_ == Popup::help)
    {
        // two columns when there is room, one otherwise
        int count = static_cast<int>(commands_.size()) + 2;
        bool wide = screen_.width() >= 92;
        int rows = std::min(wide ? (count + 1) / 2 : count, screen_.height() - 5);
        Area area = popup_frame(wide ? 90 : 48, rows + 4, "Help");
        for (int i = 0; i < count && i < rows * (wide ? 2 : 1); i++)
        {
            int x = area.x + 2 + (i / rows) * 44, y = area.y + 1 + i % rows;
            std::string key = i == 0 ? "Arrows" : i == 1 ? "Enter" : commands_[static_cast<size_t>(i) - 2].key_name;
            std::string name = i == 0 ? "Move the cursor on the board" : i == 1 ? "Pick a piece, then its square" : commands_[static_cast<size_t>(i) - 2].name;
            screen_.write(x, y, key, theme().accent, true);
            screen_.write(x + 8, y, name, theme().text, false, wide ? 35 : 36);
        }
        screen_.write(area.x + 2, area.bottom() - 2, "The mouse works everywhere too.  Esc closes this.", theme().soft, false, area.w - 4);
    }
    else if (popup_ == Popup::new_game)
    {
        static const char *const sides[] = {"White", "Black", "Random", "Both sides (two players)"};
        static const char *const starts[] = {"Normal", "This position"};
        Area area = popup_frame(54, 10, "New game");
        const std::string names[] = {"You play", "Level", "Start"};
        const std::string values[] = {sides[new_side_], levels[level_].name, starts[new_start_]};
        for (size_t row = 0; row < 3; row++)
        {
            Area line = {area.x + 1, area.y + 2 + static_cast<int>(row), area.w - 2, 1};
            if (row == picked_) screen_.fill(line, theme().picked);
            screen_.write(line.x + 2, line.y, names[row], theme().soft);
            screen_.write(line.x + 13, line.y, "◀", theme().accent);
            screen_.write(line.x + 15, line.y, values[row], theme().text, true, line.w - 20);
            screen_.write(line.right() - 3, line.y, "▶", theme().accent);
            auto change = [this, row](int by) {
                picked_ = row;
                change_new_game_row(by);
            };
            buttons_.push_back({line, [change] { change(1); }});
            buttons_.push_back({{line.x + 12, line.y, 3, 1}, [change] { change(-1); }});
        }
        button(area.x + 3, area.y + 6, "Start", true, [this] { start_new_game(); });
        if (picked_ == 3) screen_.write(area.x + 1, area.y + 6, "▶", theme().accent);
        screen_.write(area.x + 2, area.y + 8, "Arrows change  Enter starts  Esc cancels", theme().faint, false, area.w - 4);
    }
    else if (popup_ == Popup::input)
    {
        static const char *const titles[] = {"Your move", "Set up a position", "Open a game", "Save the game"};
        static const char *const helps[] = {"For example e4, Nf3, exd5, O-O, e8=Q", "Paste a FEN", "Path of a PGN file", "File name"};
        int kind = static_cast<int>(input_);
        Area area = popup_frame(input_ == Input::move ? 46 : 76, 6, titles[kind]);
        draw_field({area.x + 2, area.y + 2, area.w - 4, 1}, typed_);
        bool wrong = !input_error_.empty();
        screen_.write(area.x + 2, area.y + 4, wrong ? input_error_ : helps[kind], wrong ? theme().red : theme().faint, false, area.w - 4);
    }
    else if (popup_ == Popup::promotion)
    {
        Area area = popup_frame(44, 5, "Turn the pawn into a");
        int x = area.x + 2;
        for (size_t i = 0; i < promotions_.size(); i++)
        {
            static const std::string letters = "qrbn";
            static const char *const names[] = {"Queen", "Rook", "Bishop", "Knight"};
            x = button(x, area.y + 2, names[letters.find(promotions_[i].promotion)], i == picked_, [this, i] {
                    popup_ = Popup::none;
                    make_move(chess::Move(promotions_[i]));
                }) + 1;
        }
    }
}

void App::draw_message()
{
    if (message_.empty() || Clock::now() >= message_end_) return;
    int width = std::min(screen_.width() - 2, Screen::columns(message_) + 4);
    Area area = {screen_.width() - width - 1, screen_.height() - 2, width, 1};
    Color color = message_is_error_ ? theme().red : theme().accent;
    screen_.fill(area, theme().card);
    screen_.write(area.x, area.y, "▌", color);
    screen_.write(area.x + 2, area.y, message_, theme().text, false, width - 3);
}

void App::draw()
{
    buttons_.clear();
    screen_.start_frame();
    int width = screen_.width(), height = screen_.height();
    screen_.fill({0, 0, width, height}, theme().stage);
    if (width < 40 || height < 15)
    {
        screen_.write(0, 0, "Please make the window larger", theme().text, true);
        return;
    }
    draw_top();
    draw_bottom();
    Area middle = {0, 1, width, height - 2};
    if (sidebar_ && width >= 60)
    {
        // a second sidebar only when the board stays as large as without it
        bool two_sides = square_size(width - 64, middle.h).h == square_size(width - 30, middle.h).h && width >= 120;
        Area left = {0, middle.y, 30, middle.h};
        screen_.fill(left, theme().side);
        Area right = {width - 34, middle.y, 34, middle.h};
        if (two_sides)
        {
            screen_.fill(right, theme().side);
            draw_moves({left.x, left.y + 1, left.w, left.h - 2});
            draw_engine({right.x + 1, right.y + 1, right.w - 2, 8});
            draw_graph({right.x + 1, right.y + 10, right.w - 2, 6});
            middle.w -= right.w;
        }
        else
        {
            int engine = std::min(7, middle.h / 3), graph = middle.h >= 24 ? 5 : 0;
            draw_moves({left.x, left.y, left.w, left.h - engine - graph - 1});
            draw_engine({left.x, left.bottom() - engine - graph, left.w, engine});
            if (graph) draw_graph({left.x, left.bottom() - graph, left.w, graph});
        }
        middle.x += left.w;
        middle.w -= left.w;
    }
    draw_board(middle);
    draw_message();
    if (popup_ != Popup::none) draw_popup();
}

int App::run()
{
    if (state_.game.white == "White" && state_.game.length() == 0)
    {
        state_.game.white = "You";
        state_.game.black = "TOTO";
    }
    Terminal terminal;
    while (running_)
    {
        direct_engine();
        int width, height;
        double cell_width, cell_height;
        terminal.size(&width, &height, &cell_width, &cell_height);
        pictures_possible_ = terminal.images() != Images::none;
        screen_.set_images(terminal.images(), cell_width, cell_height);
        if (terminal.images_turned_off() && !pictures_turned_off_)
        {
            pictures_turned_off_ = true;
            say(pictures_advice, false, 12);
        }
        if (width != screen_.width() || height != screen_.height()) screen_.resize(width, height);
        draw();
        screen_.show(STDOUT_FILENO, terminal.true_color());

        // sleep until something happens; only a turning wheel or a message needs a clock
        int timeout = -1;
        if (job_ == Job::reply || job_ == Job::hint) timeout = 150;
        if (!message_.empty())
        {
            auto left = std::chrono::duration_cast<std::chrono::milliseconds>(message_end_ - Clock::now()).count();
            if (left <= 0) message_.clear();
            else timeout = timeout < 0 ? static_cast<int>(left) + 1 : std::min<int>(timeout, static_cast<int>(left) + 1);
        }
        bool engine_ready = false;
        auto events = terminal.wait(timeout, engine_.output_fd(), &engine_ready);
        spinner_ = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count() / 150 % 4);
        for (const Event &event : events) handle(event);
        // drop a search that the events made useless before reading about it
        direct_engine();
        if (engine_ready) engine_news();
    }
    return 0;
}

} // namespace

int run_tui(const std::string &program_path, const std::string &pgn_path)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
    {
        std::cerr << "toto: the full screen app needs a terminal. Run \"toto help\" to see the other commands.\n";
        return 1;
    }
    App app(program_path);
    std::string error;
    if (!pgn_path.empty() && !app.open_file(pgn_path, &error))
    {
        std::cerr << "toto: " << pgn_path << ": " << error << "\n";
        return 1;
    }
    return app.run();
}
