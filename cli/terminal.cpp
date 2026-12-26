#include "terminal.hpp"

#include "images.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

int signal_pipe[2] = {-1, -1};

void on_signal(int number)
{
    int saved = errno;
    char byte = number == SIGWINCH ? 'r' : 'q';
    if (write(signal_pipe[1], &byte, 1) < 0) {} // a full pipe already wakes us up
    errno = saved;
}

void write_all(int fd, const std::string &data)
{
    for (size_t done = 0; done < data.size();)
    {
        ssize_t count = write(fd, data.data() + done, data.size() - done);
        if (count > 0) done += static_cast<size_t>(count);
        else if (errno == EAGAIN)
        {
            pollfd ready = {fd, POLLOUT, 0};
            poll(&ready, 1, 100);
        }
        else if (errno != EINTR) return;
    }
}

// Reads one character and moves "at" behind it. Broken bytes give 0xFFFD.
uint32_t next_character(const std::string &text, size_t &at)
{
    auto byte = [&](size_t i) { return static_cast<unsigned char>(text[i]); };
    unsigned char first = byte(at);
    size_t length = first < 0x80 ? 1 : (first >> 5) == 6 ? 2 : (first >> 4) == 14 ? 3 : (first >> 3) == 30 ? 4 : 0;
    if (length == 0 || at + length > text.size())
    {
        at++;
        return 0xFFFD;
    }
    uint32_t value = length == 1 ? first : first & (0xFFu >> (length + 1));
    for (size_t i = 1; i < length; i++)
    {
        if ((byte(at + i) >> 6) != 2)
        {
            at++;
            return 0xFFFD;
        }
        value = value << 6 | (byte(at + i) & 0x3F);
    }
    at += length;
    return value;
}

void append_character(std::string &text, uint32_t value)
{
    if (value < 0x80) text += static_cast<char>(value);
    else
    {
        int more = value < 0x800 ? 1 : value < 0x10000 ? 2 : 3;
        const int marks[] = {0, 0xC0, 0xE0, 0xF0};
        text += static_cast<char>(marks[more] | static_cast<int>(value >> (6 * more)));
        while (more-- > 0) text += static_cast<char>(0x80 | ((value >> (6 * more)) & 0x3F));
    }
}

// Latin, Greek and Cyrillic letters, and the symbols that the app itself draws
bool one_column(uint32_t c)
{
    if (c < 0x20 || (c >= 0x7F && c < 0xA1) || c == 0xAD) return false;
    return c < 0x300 || (c >= 0x370 && c < 0x483) || (c >= 0x48A && c < 0x530) || (c >= 0x2010 && c <= 0x2027) ||
           (c >= 0x2190 && c <= 0x21FF) || (c >= 0x2500 && c <= 0x25FC) || (c >= 0x2654 && c <= 0x265F) || c == 0x2713;
}

int color_256(Color color)
{
    auto level = [](int value) { return value < 48 ? 0 : value < 115 ? 1 : (value - 35) / 40; };
    int low = std::min({color.r, color.g, color.b}), high = std::max({color.r, color.g, color.b});
    // dark blueish greys look much closer on the grey ramp than in the color cube
    if (high - low < 24 && high > 7 && low < 239) return 232 + std::min(23, ((low + high) / 2 - 3) / 10);
    return 16 + 36 * level(color.r) + 6 * level(color.g) + level(color.b);
}

} // namespace

Color mix(Color from, Color to, double amount)
{
    auto part = [&](uint8_t a, uint8_t b) { return static_cast<uint8_t>(a + (b - a) * amount + 0.5); };
    return {part(from.r, to.r), part(from.g, to.g), part(from.b, to.b)};
}

void Screen::resize(int width, int height)
{
    width_ = std::max(0, width);
    height_ = std::max(0, height);
    cells_.assign(static_cast<size_t>(width_) * static_cast<size_t>(height_), Cell());
    shown_.clear();
}

void Screen::fill(Area area, Color back)
{
    for (int y = std::max(0, area.y); y < std::min(height_, area.bottom()); y++)
        for (int x = std::max(0, area.x); x < std::min(width_, area.right()); x++)
        {
            Cell &cell = cells_[static_cast<size_t>(y * width_ + x)];
            cell = Cell();
            cell.back = back;
            cell.fore = back;
        }
}

void Screen::tint(Area area, Color color, double amount)
{
    for (int y = std::max(0, area.y); y < std::min(height_, area.bottom()); y++)
        for (int x = std::max(0, area.x); x < std::min(width_, area.right()); x++)
        {
            Cell &cell = cells_[static_cast<size_t>(y * width_ + x)];
            cell.back = mix(cell.back, color, amount);
            cell.fore = mix(cell.fore, color, amount);
        }
}

int Screen::columns(const std::string &text)
{
    int count = 0;
    for (size_t at = 0; at < text.size(); count++) next_character(text, at);
    return count;
}

void Screen::write(int x, int y, const std::string &text, Color fore, bool bold, int max_width)
{
    if (y < 0 || y >= height_ || max_width <= 0) return;
    bool cut = columns(text) > max_width;
    int end = x + max_width;
    for (size_t at = 0; at < text.size() && x < end && x < width_; x++)
    {
        uint32_t c = next_character(text, at);
        if (x < 0) continue;
        Cell &cell = cells_[static_cast<size_t>(y * width_ + x)];
        cell.glyph = cut && x == end - 1 ? 0x2026 : one_column(c) ? c : '?';
        cell.fore = fore;
        cell.bold = bold;
    }
}

void Screen::outline(Area area, Color color)
{
    for (int x = area.x + 1; x < area.right() - 1; x++)
        for (int y : {area.y, area.bottom() - 1}) write(x, y, "─", color);
    for (int y = area.y + 1; y < area.bottom() - 1; y++)
        for (int x : {area.x, area.right() - 1}) write(x, y, "│", color);
    write(area.x, area.y, "╭", color);
    write(area.right() - 1, area.y, "╮", color);
    write(area.x, area.bottom() - 1, "╰", color);
    write(area.right() - 1, area.bottom() - 1, "╯", color);
}

void Screen::place_piece(Area area, char piece, Color back) { pieces_.push_back({area, piece, back}); }

void Screen::remove_pieces(Area area)
{
    auto touches = [&](const Piece &piece) {
        return piece.area.x < area.right() && area.x < piece.area.right() && piece.area.y < area.bottom() && area.y < piece.area.bottom();
    };
    pieces_.erase(std::remove_if(pieces_.begin(), pieces_.end(), touches), pieces_.end());
}

void Screen::set_images(Images images, double cell_width, double cell_height)
{
    images_ = images;
    if (images == Images::sixel && (cell_width != cell_width_ || cell_height != cell_height_)) redraw_everything();
    cell_width_ = cell_width;
    cell_height_ = cell_height;
}

void Screen::show_kitty_pieces(std::string &out)
{
    // squares are filled as text, so only the piece and its place matter here
    auto same = [](const Piece &a, const Piece &b) { return a == Piece{b.area, b.piece, a.back}; };
    auto in = [&](const std::vector<Piece> &list, const Piece &piece) {
        return std::any_of(list.begin(), list.end(), [&](const Piece &other) { return same(piece, other); });
    };
    // each place on the screen is known to the terminal by its number
    auto name = [&](const Piece &piece) {
        return "i=" + std::to_string(static_cast<unsigned char>(piece.piece)) + ",p=" + std::to_string(piece.area.y * width_ + piece.area.x + 1);
    };

    double shape = pieces_.empty() ? sent_shape_ : pieces_[0].area.w * cell_width_ / (pieces_[0].area.h * cell_height_);
    if (shape != sent_shape_)
    {
        out += "\x1b_Ga=d,d=A,q=2\x1b\\"; // forget all images
        shown_pieces_.clear();
        sent_.clear();
        sent_shape_ = shape;
    }
    for (const Piece &piece : shown_pieces_)
        if (!in(pieces_, piece)) out += "\x1b_Ga=d,d=i," + name(piece) + ",q=2\x1b\\";
    for (const Piece &piece : pieces_)
    {
        if (in(shown_pieces_, piece)) continue;
        if (sent_.find(piece.piece) == std::string::npos)
        {
            sent_ += piece.piece;
            std::string data = base64(piece_png(piece.piece, shape, nullptr));
            const size_t part = 4096;
            for (size_t at = 0; at < data.size(); at += part)
            {
                out += "\x1b_G";
                if (at == 0) out += "a=t,f=100,q=2,i=" + std::to_string(static_cast<unsigned char>(piece.piece)) + ",";
                out += at + part < data.size() ? "m=1;" : "m=0;";
                out += data.substr(at, part) + "\x1b\\";
            }
        }
        char place[96];
        std::snprintf(place, sizeof(place), "\x1b[%d;%dH\x1b_Ga=p,c=%d,r=%d,C=1,q=2,", piece.area.y + 1, piece.area.x + 1, piece.area.w, piece.area.h);
        out += place + name(piece) + "\x1b\\";
    }
}

void Screen::show_iterm_pieces(std::string &out)
{
    for (const Piece &piece : pieces_)
    {
        if (std::find(shown_pieces_.begin(), shown_pieces_.end(), piece) != shown_pieces_.end()) continue;
        std::string png = piece_png(piece.piece, piece.area.w * cell_width_ / (piece.area.h * cell_height_), &piece.back);
        char start[160];
        std::snprintf(start, sizeof(start), "\x1b[%d;%dH\x1b]1337;File=inline=1;size=%zu;width=%d;height=%d;preserveAspectRatio=0;doNotMoveCursor=1:",
                      piece.area.y + 1, piece.area.x + 1, png.size(), piece.area.w, piece.area.h);
        out += start + base64(png) + "\a";
    }
}

void Screen::show_sixel_pieces(std::string &out)
{
    for (const Piece &piece : pieces_)
    {
        if (std::find(shown_pieces_.begin(), shown_pieces_.end(), piece) != shown_pieces_.end()) continue;
        out += "\x1b[" + std::to_string(piece.area.y + 1) + ";" + std::to_string(piece.area.x + 1) + "H";
        out += piece_sixel(piece.piece, static_cast<int>(piece.area.w * cell_width_), static_cast<int>(piece.area.h * cell_height_), piece.back);
    }
}

void Screen::show(int fd, bool true_color)
{
    bool everything = shown_.size() != cells_.size();
    if (everything) shown_pieces_.clear();
    if (images_ == Images::none) pieces_.clear();

    // in iTerm2 images replace the characters, so those are neither written nor there afterwards
    std::vector<bool> covered(cells_.size(), false);
    if (images_ == Images::iterm)
        for (const Piece &piece : pieces_)
            for (int y = piece.area.y; y < std::min(height_, piece.area.bottom()); y++)
                for (int x = piece.area.x; x < std::min(width_, piece.area.right()); x++) covered[static_cast<size_t>(y * width_ + x)] = true;
    // Sixel images disappear when the characters under them are written again. That happens when
    // their color changes, for example behind a dialog, so the pieces take part in that.
    if (images_ == Images::sixel)
        for (Piece &piece : pieces_) piece.back = cells_[static_cast<size_t>(piece.area.y * width_ + piece.area.x)].back;
    if (images_ == Images::sixel && !everything)
    {
        auto clean = [&](const std::vector<Piece> &pieces, const std::vector<Piece> &others) {
            for (const Piece &piece : pieces)
                if (std::find(others.begin(), others.end(), piece) == others.end())
                    for (int y = piece.area.y; y < std::min(height_, piece.area.bottom()); y++)
                        for (int x = piece.area.x; x < std::min(width_, piece.area.right()); x++) shown_[static_cast<size_t>(y * width_ + x)].glyph = 0;
        };
        clean(shown_pieces_, pieces_);
        clean(pieces_, shown_pieces_);
    }
    std::string out = "\x1b[?2026h"; // terminals that know this draw the frame in one go
    char code[48];
    auto set_color = [&](int target, Color color) {
        if (true_color) std::snprintf(code, sizeof(code), "\x1b[%d;2;%d;%d;%dm", target, color.r, color.g, color.b);
        else std::snprintf(code, sizeof(code), "\x1b[%d;5;%dm", target, color_256(color));
        out += code;
    };

    if (everything && images_ == Images::kitty) out += "\x1b_Ga=d,d=a,q=2\x1b\\"; // take all images off the screen

    const Cell *style = nullptr;
    for (int y = 0; y < height_; y++)
    {
        int cursor = -1;
        for (int x = 0; x < width_; x++)
        {
            size_t index = static_cast<size_t>(y * width_ + x);
            const Cell &cell = cells_[index];
            if (covered[index] || (!everything && cell == shown_[index])) continue;
            if (cursor != x)
            {
                std::snprintf(code, sizeof(code), "\x1b[%d;%dH", y + 1, x + 1);
                out += code;
            }
            if (!style || style->bold != cell.bold) out += cell.bold ? "\x1b[1m" : "\x1b[22m";
            if (!style || !(style->fore == cell.fore)) set_color(38, cell.fore);
            if (!style || !(style->back == cell.back)) set_color(48, cell.back);
            style = &cell;
            append_character(out, cell.glyph);
            bool chess_piece = cell.glyph >= 0x2654 && cell.glyph <= 0x265F;
            if (chess_piece) out += "\xEF\xB8\x8E"; // text style: without it Macs draw the pawn as an emoji
            // some fonts give symbols another width, so place the cursor again after them
            cursor = cell.glyph < 0x2000 ? x + 1 : -1;
        }
    }
    if (images_ == Images::kitty) show_kitty_pieces(out);
    if (images_ == Images::iterm) show_iterm_pieces(out);
    if (images_ == Images::sixel) show_sixel_pieces(out);
    out += "\x1b[?2026l";
    shown_ = cells_;
    shown_pieces_ = pieces_;
    for (size_t i = 0; i < covered.size(); i++)
        if (covered[i]) shown_[i].glyph = 0; // no real character, so it is written again once the image is gone
    write_all(fd, out);
}

size_t KeyReader::sequence(size_t at, std::vector<Event> &events)
{
    // returns how many bytes were used, 0 when the rest has not arrived yet
    size_t left = pending_.size() - at;
    auto send = [&](uint32_t code, bool ctrl = false) {
        Event event;
        event.code = code;
        event.ctrl = ctrl;
        events.push_back(event);
    };
    auto letter_key = [](char c) -> uint32_t {
        switch (c)
        {
            case 'A': return key_up;
            case 'B': return key_down;
            case 'C': return key_right;
            case 'D': return key_left;
            case 'H': return key_home;
            case 'F': return key_end;
            case 'Z': return key_back_tab;
            default: return key_none;
        }
    };

    unsigned char first = static_cast<unsigned char>(pending_[at]);
    if (first != 27)
    {
        if (first == '\r' || first == '\n') send(key_enter);
        else if (first == '\t') send(key_tab);
        else if (first == 127 || first == 8) send(key_backspace);
        else if (first >= 1 && first <= 26) send('a' + first - 1u, true);
        else if (first >= 0x80)
        {
            size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
            if (first >= 0xC0 && left < length) return 0;
            size_t end = at;
            uint32_t c = next_character(pending_, end);
            if (c != 0xFFFD) send(c);
            return end - at;
        }
        else if (first >= 32) send(first);
        return 1;
    }

    if (left < 2) return 0;
    if (pending_[at + 1] == 'O')
    {
        if (left < 3) return 0;
        if (uint32_t code = letter_key(pending_[at + 2])) send(code);
        return 3;
    }
    if (pending_[at + 1] == '_')
    {
        // the answer to our question about images
        size_t end = pending_.find("\x1b\\", at);
        if (end == std::string::npos) return 0;
        if (pending_.compare(at, end - at, "\x1b_Gi=31;OK") == 0)
        {
            Event event;
            event.kind = Event::kitty_images;
            events.push_back(event);
        }
        return end + 2 - at;
    }
    if (pending_[at + 1] != '[')
    {
        // Alt with a key does nothing here; two Escapes in a row are two keys
        if (pending_[at + 1] == 27)
        {
            send(key_escape);
            return 1;
        }
        return 2;
    }

    size_t end = at + 2;
    while (end < pending_.size() && (pending_[end] < '@' || pending_[end] > '~')) end++;
    if (end == pending_.size()) return end - at > 64 ? end - at : 0;
    std::string body = pending_.substr(at + 2, end - at - 2);
    char last = pending_[end];

    if (!body.empty() && body[0] == '<')
    {
        int button = 0, x = 0, y = 0;
        if (std::sscanf(body.c_str(), "<%d;%d;%d", &button, &x, &y) == 3)
        {
            Event event;
            event.x = x - 1;
            event.y = y - 1;
            if (button == 64 || button == 65)
            {
                event.kind = Event::wheel;
                event.direction = button == 64 ? -1 : 1;
                events.push_back(event);
            }
            else if (button < 64 && (button & 32))
            {
                event.kind = Event::move;
                events.push_back(event);
            }
            else if (button == 0 && last == 'M')
            {
                event.kind = Event::click;
                events.push_back(event);
            }
        }
    }
    else if (last == '~')
    {
        switch (std::atoi(body.c_str()))
        {
            case 1: case 7: send(key_home); break;
            case 3: send(key_delete); break;
            case 4: case 8: send(key_end); break;
            case 5: send(key_page_up); break;
            case 6: send(key_page_down); break;
            case 200: in_paste_ = true; break;
            default: break;
        }
    }
    else if (last == 'c' && !body.empty() && body[0] == '?')
    {
        // a list of numbers, where 4 stands for sixel images
        Event event;
        event.kind = Event::abilities;
        event.sixel = (body + ";").find(";4;") != std::string::npos;
        events.push_back(event);
    }
    else if (last == 't')
    {
        Event event;
        event.kind = Event::cell_size;
        if (std::sscanf(body.c_str(), "6;%d;%d", &event.y, &event.x) == 2 && event.x > 0 && event.y > 0) events.push_back(event);
    }
    else if (uint32_t code = letter_key(last)) send(code);
    return end + 1 - at;
}

void KeyReader::feed(const std::string &bytes, std::vector<Event> &events)
{
    pending_ += bytes;
    size_t at = 0;
    while (at < pending_.size())
    {
        if (in_paste_)
        {
            const std::string marker = "\x1b[201~";
            size_t end = pending_.find(marker, at);
            if (end == std::string::npos) break;
            Event event;
            event.kind = Event::paste;
            event.text = pending_.substr(at, end - at);
            events.push_back(event);
            in_paste_ = false;
            at = end + marker.size();
            continue;
        }
        size_t used = sequence(at, events);
        if (used == 0) break;
        at += used;
    }
    pending_.erase(0, at);
}

void KeyReader::give_up_waiting(std::vector<Event> &events)
{
    if (pending_ == "\x1b")
    {
        Event event;
        event.code = key_escape;
        events.push_back(event);
    }
    pending_.clear();
}

Terminal::Terminal()
{
    const char *program = std::getenv("TERM_PROGRAM"), *depth = std::getenv("COLORTERM");
    bool promised = depth && (!std::strcmp(depth, "truecolor") || !std::strcmp(depth, "24bit"));
    // Apple's Terminal shows wrong colors for 24 bit codes before macOS 26
    true_color_ = promised || !program || std::strcmp(program, "Apple_Terminal") != 0;

    // TOTO_IMAGES=kitty, iterm, sixel or off overrides what we find out
    const char *chosen = std::getenv("TOTO_IMAGES"), *local = std::getenv("LC_TERMINAL");
    std::string wanted = chosen ? chosen : "", name = program ? program : "";
    in_vscode_ = name == "vscode"; // and the editors made from it, such as Cursor
    if (wanted == "kitty") images_ = Images::kitty;
    else if (wanted == "iterm") images_ = Images::iterm;
    else if (wanted == "sixel") images_ = Images::sixel;
    else if (wanted.empty() && !std::getenv("TMUX")) // tmux loses images, even those it knows
    {
        if (name == "iTerm.app" || name == "WezTerm" || (local && !std::strcmp(local, "iTerm2"))) images_ = Images::iterm;
        else asked_ = name != "Apple_Terminal"; // which has no images and would print the question
    }

    if (pipe(signal_pipe) == 0)
        for (int fd : signal_pipe)
        {
            fcntl(fd, F_SETFL, O_NONBLOCK);
            fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
    for (int number : {SIGWINCH, SIGTERM, SIGHUP, SIGINT})
    {
        struct sigaction action = {};
        action.sa_handler = on_signal;
        sigaction(number, &action, nullptr);
    }

    tcgetattr(STDIN_FILENO, &saved_);
    termios raw = saved_;
    cfmakeraw(&raw);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    // second screen, no cursor, mouse with movement, exact mouse positions, marked pastes
    write_all(STDOUT_FILENO, "\x1b[?1049h\x1b[?25l\x1b[?1003h\x1b[?1006h\x1b[?2004h");
    // VS Code says yes to kitty images as well, but shows each image only once.
    // Every terminal answers the last question, so after that we know everything.
    if (asked_ && !in_vscode_) write_all(STDOUT_FILENO, "\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\");
    if (asked_ || images_ == Images::sixel) write_all(STDOUT_FILENO, "\x1b[16t");
    if (asked_) write_all(STDOUT_FILENO, "\x1b[c");
}

Terminal::~Terminal()
{
    if (images_ == Images::kitty) write_all(STDOUT_FILENO, "\x1b_Ga=d,d=A,q=2\x1b\\");
    write_all(STDOUT_FILENO, "\x1b[?2004l\x1b[?1006l\x1b[?1003l\x1b[0m\x1b[?25h\x1b[?1049l");
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_);
}

void Terminal::size(int *width, int *height, double *cell_width, double *cell_height) const
{
    winsize window = {};
    bool known = ioctl(STDOUT_FILENO, TIOCGWINSZ, &window) == 0 && window.ws_col && window.ws_row;
    *width = known ? window.ws_col : 80;
    *height = known ? window.ws_row : 24;
    bool measured = known && window.ws_xpixel && window.ws_ypixel;
    // most fonts are about twice as high as wide, and Windows Terminal scales images as if it was 10 to 20
    *cell_width = cell_width_ ? cell_width_ : measured ? static_cast<double>(window.ws_xpixel) / window.ws_col : 10;
    *cell_height = cell_height_ ? cell_height_ : measured ? static_cast<double>(window.ws_ypixel) / window.ws_row : 20;
}

std::vector<Event> Terminal::wait(int timeout_ms, int extra_fd, bool *extra_ready)
{
    const int escape_ms = 40;
    std::vector<Event> events;
    *extra_ready = false;
    bool half_key = reader_.waiting();
    if (half_key) timeout_ms = timeout_ms < 0 ? escape_ms : std::min(timeout_ms, escape_ms);

    pollfd ready[3] = {{STDIN_FILENO, POLLIN, 0}, {signal_pipe[0], POLLIN, 0}, {extra_fd, POLLIN, 0}};
    int count = poll(ready, 3, timeout_ms);
    if (count < 0) return events;

    char bytes[4096];
    if (ready[1].revents)
    {
        ssize_t length = read(signal_pipe[0], bytes, sizeof(bytes));
        Event event;
        event.kind = length > 0 && std::memchr(bytes, 'q', static_cast<size_t>(length)) ? Event::hang_up : Event::resize;
        events.push_back(event);
        if ((asked_ || images_ == Images::sixel) && event.kind == Event::resize) write_all(STDOUT_FILENO, "\x1b[16t"); // the font may have changed
    }
    if (ready[0].revents)
    {
        ssize_t length = read(STDIN_FILENO, bytes, sizeof(bytes));
        if (length > 0) reader_.feed(std::string(bytes, static_cast<size_t>(length)), events);
        else if ((ready[0].revents & (POLLHUP | POLLERR | POLLNVAL)) || (length < 0 && errno != EINTR && errno != EAGAIN))
        {
            Event event;
            event.kind = Event::hang_up;
            events.push_back(event);
        }
    }
    else if (half_key) reader_.give_up_waiting(events);
    for (const Event &event : events)
    {
        if (event.kind == Event::kitty_images && asked_ && images_ == Images::none) images_ = Images::kitty;
        if (event.kind == Event::cell_size)
        {
            cell_width_ = event.x;
            cell_height_ = event.y;
        }
        if (event.kind == Event::abilities)
        {
            answered_ = true;
            if (event.sixel && asked_ && images_ == Images::none) images_ = in_vscode_ ? Images::iterm : Images::sixel;
        }
    }
    *extra_ready = ready[2].revents != 0;
    return events;
}
