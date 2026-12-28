#include "chess.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <map>
#include <sstream>

namespace chess {

const char *const start_fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

namespace {

const int knight_steps[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
// the first four go straight, the last four go diagonally
const int king_steps[8][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}, {1, 1}, {1, -1}, {-1, -1}, {-1, 1}};

bool is_white(char piece) { return piece >= 'A' && piece <= 'Z'; }
char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
char upper(char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); }
char colored(char piece, bool white) { return white ? upper(piece) : lower(piece); }

// square one step away, or -1 off the board
int step(int square, int files, int ranks)
{
    int file = file_of(square) + files, rank = rank_of(square) + ranks;
    if (file < 0 || file > 7 || rank < 0 || rank > 7) return -1;
    return make_square(file, rank);
}

int number_or(const std::string &text, int fallback)
{
    if (text.empty() || text.size() > 6 || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); }))
        return fallback;
    return std::atoi(text.c_str());
}

} // namespace

std::string square_name(int square)
{
    return {static_cast<char>('a' + file_of(square)), static_cast<char>('1' + rank_of(square))};
}

std::string to_uci(const Move &move)
{
    std::string text = square_name(move.from) + square_name(move.to);
    if (move.promotion) text += move.promotion;
    return text;
}

std::optional<Position> Position::from_fen(const std::string &fen, std::string *error)
{
    auto fail = [&](const char *why) {
        if (error) *error = why;
        return std::nullopt;
    };

    std::istringstream words(fen);
    std::string placement, side = "w", rights = "-", target = "-", halfmoves, number;
    words >> placement >> side >> rights >> target >> halfmoves >> number;

    Position position;
    int file = 0, rank = 7;
    for (char c : placement)
    {
        if (c == '/')
        {
            if (file != 8 || rank == 0) return fail("each of the 8 rows needs 8 squares");
            file = 0;
            rank--;
        }
        else if (c >= '1' && c <= '8') file += c - '0';
        else if (std::string("pnbrqkPNBRQK").find(c) != std::string::npos)
        {
            if (file > 7) return fail("each of the 8 rows needs 8 squares");
            position.board[static_cast<size_t>(make_square(file, rank))] = c;
            file++;
        }
        else return fail("this is not a FEN position");
        if (file > 8) return fail("each of the 8 rows needs 8 squares");
    }
    if (rank != 0 || file != 8) return fail("this is not a complete FEN position");

    if (side != "w" && side != "b") return fail("the side to move has to be w or b");
    position.white_to_move = side == "w";

    const auto &board = position.board;
    if (std::count(board.begin(), board.end(), 'K') != 1 || std::count(board.begin(), board.end(), 'k') != 1)
        return fail("each side needs exactly one king");
    for (int i = 0; i < 8; i++)
        for (int square : {make_square(i, 0), make_square(i, 7)})
            if (lower(board[static_cast<size_t>(square)]) == 'p')
                return fail("pawns can't stand on the first or last row");
    if (position.is_attacked(position.king_square(!position.white_to_move), position.white_to_move))
        return fail("the side that just moved is still in check");

    // keep only the castling rights that the pieces allow
    const struct { char right; int king, rook; } corners[] = {{'K', 4, 7}, {'Q', 4, 0}, {'k', 60, 63}, {'q', 60, 56}};
    for (const auto &corner : corners)
    {
        bool white = is_white(corner.right);
        if (rights.find(corner.right) != std::string::npos &&
            board[static_cast<size_t>(corner.king)] == colored('k', white) &&
            board[static_cast<size_t>(corner.rook)] == colored('r', white))
            position.castling += corner.right;
    }

    if (target.size() == 2 && target[0] >= 'a' && target[0] <= 'h' && target[1] == (position.white_to_move ? '6' : '3'))
    {
        int square = make_square(target[0] - 'a', target[1] - '1');
        int back = position.white_to_move ? -1 : 1;
        int pushed = step(square, 0, back), origin = step(square, 0, -back);
        char pawn = colored('p', position.white_to_move);
        bool possible = !board[static_cast<size_t>(square)] && !board[static_cast<size_t>(origin)] &&
                        board[static_cast<size_t>(pushed)] == colored('p', !position.white_to_move);
        for (int side_step : {-1, 1})
        {
            int neighbour = step(square, side_step, back);
            if (possible && neighbour >= 0 && board[static_cast<size_t>(neighbour)] == pawn) position.en_passant = square;
        }
    }

    position.halfmove_clock = number_or(halfmoves, 0);
    position.move_number = std::max(1, number_or(number, 1));
    return position;
}

std::string Position::fen() const
{
    std::string text;
    for (int rank = 7; rank >= 0; rank--)
    {
        int empty = 0;
        for (int file = 0; file < 8; file++)
        {
            char piece = board[static_cast<size_t>(make_square(file, rank))];
            if (!piece)
            {
                empty++;
                continue;
            }
            if (empty) text += static_cast<char>('0' + empty);
            empty = 0;
            text += piece;
        }
        if (empty) text += static_cast<char>('0' + empty);
        if (rank) text += '/';
    }
    text += white_to_move ? " w " : " b ";
    text += castling.empty() ? "-" : castling;
    text += " " + (en_passant < 0 ? "-" : square_name(en_passant));
    return text + " " + std::to_string(halfmove_clock) + " " + std::to_string(move_number);
}

bool Position::is_attacked(int square, bool by_white) const
{
    auto holds = [&](int at, char piece) { return at >= 0 && board[static_cast<size_t>(at)] == colored(piece, by_white); };

    int pawn_rank = by_white ? -1 : 1;
    if (holds(step(square, -1, pawn_rank), 'p') || holds(step(square, 1, pawn_rank), 'p')) return true;
    for (const auto &s : knight_steps)
        if (holds(step(square, s[0], s[1]), 'n')) return true;
    for (int i = 0; i < 8; i++)
    {
        int at = step(square, king_steps[i][0], king_steps[i][1]);
        if (holds(at, 'k')) return true;
        while (at >= 0 && !board[static_cast<size_t>(at)]) at = step(at, king_steps[i][0], king_steps[i][1]);
        if (holds(at, 'q') || holds(at, i < 4 ? 'r' : 'b')) return true;
    }
    return false;
}

int Position::king_square(bool white) const
{
    return static_cast<int>(std::find(board.begin(), board.end(), white ? 'K' : 'k') - board.begin());
}

bool Position::in_check() const { return is_attacked(king_square(white_to_move), !white_to_move); }

std::vector<Move> Position::pseudo_legal_moves() const
{
    std::vector<Move> moves;
    auto piece_at = [&](int square) { return board[static_cast<size_t>(square)]; };

    for (int from = 0; from < 64; from++)
    {
        char piece = piece_at(from);
        if (!piece || is_white(piece) != white_to_move) continue;
        char type = lower(piece);

        if (type == 'p')
        {
            int forward = white_to_move ? 1 : -1;
            auto add = [&](int to) {
                if (rank_of(to) != 0 && rank_of(to) != 7) moves.push_back({from, to, 0});
                else
                    for (char promotion : {'q', 'r', 'b', 'n'}) moves.push_back({from, to, promotion});
            };
            int to = step(from, 0, forward);
            if (to >= 0 && !piece_at(to))
            {
                add(to);
                int two = step(to, 0, forward);
                if (rank_of(from) == (white_to_move ? 1 : 6) && !piece_at(two)) moves.push_back({from, two, 0});
            }
            for (int side : {-1, 1})
            {
                to = step(from, side, forward);
                if (to < 0) continue;
                if (to == en_passant || (piece_at(to) && is_white(piece_at(to)) != white_to_move)) add(to);
            }
            continue;
        }

        bool slides = type == 'b' || type == 'r' || type == 'q';
        int first = type == 'b' ? 4 : 0, last = type == 'r' ? 4 : 8;
        for (int i = first; i < last; i++)
        {
            const int *s = type == 'n' ? knight_steps[i] : king_steps[i];
            for (int to = step(from, s[0], s[1]); to >= 0; to = step(to, s[0], s[1]))
            {
                if (piece_at(to) && is_white(piece_at(to)) == white_to_move) break;
                moves.push_back({from, to, 0});
                if (piece_at(to) || !slides) break;
            }
        }

        if (type == 'k' && !in_check())
        {
            // the king may not cross an attacked square; its last square is checked with all other moves
            auto empty = [&](int a) { return !piece_at(a); };
            if (castling.find(colored('k', white_to_move)) != std::string::npos && empty(from + 1) && empty(from + 2) &&
                !is_attacked(from + 1, !white_to_move))
                moves.push_back({from, from + 2, 0});
            if (castling.find(colored('q', white_to_move)) != std::string::npos && empty(from - 1) && empty(from - 2) &&
                empty(from - 3) && !is_attacked(from - 1, !white_to_move))
                moves.push_back({from, from - 2, 0});
        }
    }
    return moves;
}

std::vector<Move> Position::legal_moves() const
{
    std::vector<Move> moves = pseudo_legal_moves();
    moves.erase(std::remove_if(moves.begin(), moves.end(),
                               [&](const Move &move) {
                                   Position next = *this;
                                   next.play(move);
                                   return next.is_attacked(next.king_square(white_to_move), !white_to_move);
                               }),
                moves.end());
    return moves;
}

void Position::play(const Move &move)
{
    auto cell = [&](int square) -> char & { return board[static_cast<size_t>(square)]; };
    char piece = cell(move.from);
    bool pawn = lower(piece) == 'p';
    bool resets_clock = pawn || cell(move.to);

    if (pawn && move.to == en_passant) cell(make_square(file_of(move.to), rank_of(move.from))) = 0;
    cell(move.to) = move.promotion ? colored(move.promotion, white_to_move) : piece;
    cell(move.from) = 0;

    if (lower(piece) == 'k' && std::abs(move.to - move.from) == 2)
    {
        int rook = move.to > move.from ? move.from + 3 : move.from - 4;
        cell((move.from + move.to) / 2) = cell(rook);
        cell(rook) = 0;
    }

    // moving from, or taking on, a king's or rook's first square ends the right
    const struct { char right; int king, rook; } corners[] = {{'K', 4, 7}, {'Q', 4, 0}, {'k', 60, 63}, {'q', 60, 56}};
    for (const auto &corner : corners)
        for (int square : {move.from, move.to})
            if (square == corner.king || square == corner.rook)
                castling.erase(std::remove(castling.begin(), castling.end(), corner.right), castling.end());

    en_passant = -1;
    if (pawn && std::abs(move.to - move.from) == 16)
        for (int side : {-1, 1})
        {
            int neighbour = step(move.to, side, 0);
            if (neighbour >= 0 && cell(neighbour) == colored('p', !white_to_move)) en_passant = (move.from + move.to) / 2;
        }

    halfmove_clock = resets_clock ? 0 : halfmove_clock + 1;
    if (!white_to_move) move_number++;
    white_to_move = !white_to_move;
}

std::string Position::repetition_key() const
{
    Position copy = *this;
    copy.halfmove_clock = 0;
    copy.move_number = 1;
    // a pinned pawn can't really take en passant
    if (en_passant >= 0)
    {
        bool takes = false;
        for (const Move &move : legal_moves())
            if (move.to == en_passant && lower(board[static_cast<size_t>(move.from)]) == 'p') takes = true;
        if (!takes) copy.en_passant = -1;
    }
    return copy.fen();
}

bool Position::insufficient_material() const
{
    int knights = 0, bishops[2] = {0, 0};
    for (int square = 0; square < 64; square++)
    {
        char type = lower(board[static_cast<size_t>(square)]);
        if (type == 'p' || type == 'r' || type == 'q') return false;
        if (type == 'n') knights++;
        if (type == 'b') bishops[(file_of(square) + rank_of(square)) & 1]++;
    }
    // one minor piece, or only bishops that all live on the same color
    if (knights) return knights == 1 && !bishops[0] && !bishops[1];
    return !bishops[0] || !bishops[1];
}

std::string to_san(const Position &position, const Move &move)
{
    char piece = position.board[static_cast<size_t>(move.from)];
    char type = lower(piece);
    bool takes = position.board[static_cast<size_t>(move.to)] || (type == 'p' && move.to == position.en_passant);
    std::string text;

    if (type == 'k' && std::abs(move.to - move.from) == 2) text = move.to > move.from ? "O-O" : "O-O-O";
    else
    {
        if (type == 'p')
        {
            if (takes) text += square_name(move.from)[0];
        }
        else
        {
            text += upper(type);
            bool other = false, same_file = false, same_rank = false;
            for (const Move &rival : position.legal_moves())
            {
                if (rival.to != move.to || rival.from == move.from || position.board[static_cast<size_t>(rival.from)] != piece) continue;
                other = true;
                same_file |= file_of(rival.from) == file_of(move.from);
                same_rank |= rank_of(rival.from) == rank_of(move.from);
            }
            if (other && (!same_file || same_rank)) text += square_name(move.from)[0];
            if (same_file) text += square_name(move.from)[1];
        }
        if (takes) text += 'x';
        text += square_name(move.to);
        if (move.promotion) text += std::string("=") + upper(move.promotion);
    }

    Position next = position;
    next.play(move);
    if (next.in_check()) text += next.legal_moves().empty() ? '#' : '+';
    return text;
}

std::optional<Move> parse_move(const Position &position, const std::string &text)
{
    // notation without the signs that carry no information
    auto clean = [](const std::string &raw) {
        std::string out;
        for (char c : raw)
            if (std::string("+#!?=x-: \t\r\n").find(c) == std::string::npos) out += c == '0' ? 'O' : c;
        return out;
    };
    auto lowered = [](std::string raw) {
        std::transform(raw.begin(), raw.end(), raw.begin(), lower);
        return raw;
    };
    const std::string wanted = clean(text);
    if (wanted.empty()) return std::nullopt;

    std::vector<Move> loose;
    for (const Move &move : position.legal_moves())
    {
        std::string san = clean(to_san(position, move)), uci = to_uci(move);
        char piece = position.board[static_cast<size_t>(move.from)];
        std::string longer = lower(piece) == 'p' ? "" : std::string(1, upper(piece)) + square_name(move.from) + square_name(move.to);
        if (wanted == san || lowered(wanted) == uci || wanted == longer) return move;
        // "e8" and "e7e8" mean a queen, "nf3" means Nf3 unless a pawn move fits as well
        if (lowered(wanted) == lowered(san) || (move.promotion == 'q' && lowered(wanted + "q") == uci) ||
            (move.promotion == 'q' && wanted + "Q" == san))
            loose.push_back(move);
        // more detail than needed, such as "Ngf3" when only one knight can go there
        else if (wanted.size() == 4 && !longer.empty() && wanted[0] == longer[0] && wanted.substr(2) == square_name(move.to) &&
                 square_name(move.from).find(wanted[1]) != std::string::npos)
            loose.push_back(move);
    }
    if (loose.size() == 1) return loose[0];
    return std::nullopt;
}

std::string line_to_san(Position position, const std::vector<std::string> &uci_moves, size_t limit)
{
    std::string text;
    for (size_t i = 0; i < uci_moves.size() && i < limit; i++)
    {
        auto move = parse_move(position, uci_moves[i]);
        if (!move) break;
        if (position.white_to_move) text += std::to_string(position.move_number) + ". ";
        else if (i == 0) text += std::to_string(position.move_number) + "... ";
        text += to_san(position, *move) + " ";
        position.play(*move);
    }
    if (!text.empty()) text.pop_back();
    return text;
}

unsigned long long perft(const Position &position, int depth)
{
    if (depth <= 0) return 1;
    std::vector<Move> moves = position.legal_moves();
    if (depth == 1) return moves.size();
    unsigned long long nodes = 0;
    for (const Move &move : moves)
    {
        Position next = position;
        next.play(move);
        nodes += perft(next, depth - 1);
    }
    return nodes;
}

Game::Game() : Game(*Position::from_fen(start_fen)) {}

Game::Game(const Position &start) : positions_{start} {}

void Game::play(const Move &move)
{
    sans_.push_back(to_san(last(), move));
    moves_.push_back(move);
    Position next = last();
    next.play(move);
    positions_.push_back(next);
}

void Game::truncate(int length)
{
    if (length >= this->length()) return;
    moves_.resize(static_cast<size_t>(length));
    sans_.resize(static_cast<size_t>(length));
    positions_.resize(static_cast<size_t>(length) + 1);
    result_override.clear();
}

std::string Game::ending(int ply) const
{
    const Position &position = at(ply);
    if (position.legal_moves().empty())
    {
        if (!position.in_check()) return "Draw by stalemate";
        return position.white_to_move ? "Black wins by checkmate" : "White wins by checkmate";
    }
    if (position.insufficient_material()) return "Draw, no side can checkmate";
    if (position.halfmove_clock >= 100) return "Draw by the fifty-move rule";
    if (position.halfmove_clock >= 8)
    {
        const std::string key = position.repetition_key();
        int seen = 0;
        for (int i = ply; i >= 0 && i >= ply - position.halfmove_clock; i -= 2)
            if (at(i).repetition_key() == key) seen++;
        if (seen >= 3) return "Draw by repetition";
    }
    if (ply == length() && result_override == "1-0") return "White wins, Black resigned";
    if (ply == length() && result_override == "0-1") return "Black wins, White resigned";
    if (ply == length() && result_override == "1/2-1/2") return "Draw agreed";
    return "";
}

std::string Game::result() const
{
    if (!result_override.empty()) return result_override;
    std::string why = ending(length());
    if (why.empty()) return "*";
    if (why.rfind("White", 0) == 0) return "1-0";
    if (why.rfind("Black", 0) == 0) return "0-1";
    return "1/2-1/2";
}

std::string Game::uci_position(int ply) const
{
    std::string start = at(0).fen();
    std::string command = start == start_fen ? "position startpos" : "position fen " + start;
    if (ply > 0) command += " moves";
    for (int i = 0; i < ply; i++) command += " " + to_uci(move(i));
    return command;
}

std::string Game::to_pgn() const
{
    auto tag = [](const std::string &name, const std::string &value) {
        std::string safe;
        for (char c : value)
        {
            if (c == '"' || c == '\\') safe += '\\';
            safe += c;
        }
        return "[" + name + " \"" + safe + "\"]\n";
    };
    char date[16];
    std::time_t now = std::time(nullptr);
    std::strftime(date, sizeof(date), "%Y.%m.%d", std::localtime(&now));

    std::string text = tag("Event", "TOTO game") + tag("Site", "?") + tag("Date", date) + tag("Round", "-") +
                       tag("White", white) + tag("Black", black) + tag("Result", result());
    if (at(0).fen() != start_fen) text += tag("SetUp", "1") + tag("FEN", at(0).fen());
    text += "\n";

    std::string line;
    auto add = [&](const std::string &word) {
        if (line.size() + word.size() + 1 > 79)
        {
            text += line + "\n";
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    };
    for (int i = 0; i < length(); i++)
    {
        if (at(i).white_to_move) add(std::to_string(at(i).move_number) + ".");
        else if (i == 0) add(std::to_string(at(i).move_number) + "...");
        add(san(i));
    }
    add(result());
    return text + line + "\n";
}

std::optional<Game> Game::from_pgn(const std::string &text, std::string *error)
{
    auto fail = [&](const std::string &why) {
        if (error) *error = why;
        return std::nullopt;
    };

    std::map<std::string, std::string> tags;
    std::vector<std::string> words;
    std::string word;
    int variation = 0;
    bool line_start = true;
    auto end_word = [&] {
        if (!word.empty() && variation == 0) words.push_back(word);
        word.clear();
    };

    for (size_t i = 0; i < text.size(); i++)
    {
        char c = text[i];
        if (c == '[' && line_start && variation == 0)
        {
            if (!words.empty()) break; // tags of the next game
            size_t name_end = text.find_first_of(" \"\n", i);
            size_t quote = text.find_first_of("\"\n", i);
            if (quote == std::string::npos || text[quote] != '"') return fail("a header line is broken");
            std::string value;
            size_t at = quote + 1;
            for (; at < text.size() && text[at] != '"' && text[at] != '\n'; at++)
            {
                if (text[at] == '\\' && at + 1 < text.size()) at++;
                value += text[at];
            }
            tags[text.substr(i + 1, name_end - i - 1)] = value;
            i = text.find('\n', at);
            if (i == std::string::npos) break;
            continue;
        }
        if (c == '{' || c == ';' || (c == '%' && line_start))
        {
            end_word();
            i = text.find(c == '{' ? '}' : '\n', i);
            if (i == std::string::npos) break;
            line_start = text[i] == '\n';
            continue;
        }
        line_start = c == '\n';
        if (c == '(' || c == ')')
        {
            end_word();
            variation = std::max(0, variation + (c == '(' ? 1 : -1));
        }
        else if (std::isspace(static_cast<unsigned char>(c))) end_word();
        else
        {
            word += c;
            // "1.e4" is a number and a move
            if (c == '.' && std::isdigit(static_cast<unsigned char>(word[0]))) word.clear();
        }
    }
    end_word();
    if (tags.empty() && words.empty()) return fail("there is no game in the file");

    Position start = *Position::from_fen(start_fen);
    if (tags.count("FEN"))
    {
        std::string why;
        auto position = Position::from_fen(tags["FEN"], &why);
        if (!position) return fail("the starting position is not legal: " + why);
        start = *position;
    }

    Game game(start);
    if (tags.count("White")) game.white = tags["White"];
    if (tags.count("Black")) game.black = tags["Black"];
    for (const std::string &item : words)
    {
        if (item == "1-0" || item == "0-1" || item == "1/2-1/2" || item == "*")
        {
            if (item != "*" && game.ending(game.length()).empty()) game.result_override = item;
            break;
        }
        if (item[0] == '$' || item == "e.p." || item.find_first_not_of("!?.") == std::string::npos ||
            item.find_first_not_of("0123456789") == std::string::npos)
            continue;
        auto move = parse_move(game.last(), item);
        if (!move)
            return fail("move " + std::to_string(game.last().move_number) + (game.last().white_to_move ? " of White" : " of Black") +
                        " is not legal: " + item);
        game.play(*move);
    }
    return game;
}

} // namespace chess
