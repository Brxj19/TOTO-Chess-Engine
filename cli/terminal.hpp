// Full screen drawing, keyboard and mouse for the terminal app.
#pragma once

#include <cstdint>
#include <string>
#include <termios.h>
#include <vector>

struct Color
{
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Color &other) const { return r == other.r && g == other.g && b == other.b; }
};

constexpr Color rgb(uint32_t hex)
{
    return {static_cast<uint8_t>(hex >> 16), static_cast<uint8_t>(hex >> 8), static_cast<uint8_t>(hex)};
}

// amount 0 gives "from", 1 gives "to"
Color mix(Color from, Color to, double amount);

struct Area
{
    int x = 0, y = 0, w = 0, h = 0;
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool has(int px, int py) const { return px >= x && px < right() && py >= y && py < bottom(); }
};

// How the terminal shows images, if it can
enum class Images
{
    none,
    kitty, // kitty, Ghostty and others: images are sent once and then placed above the text
    iterm, // iTerm2, WezTerm and VS Code: an image takes the place of the characters under it
    sixel, // foot, xterm, Windows Terminal and others: drawn over the characters, until those are written again
};

// A grid of characters. Every character used by the app is one column wide;
// anything else, for example in a player's name, is shown as "?".
class Screen
{
public:
    void resize(int width, int height);
    int width() const { return width_; }
    int height() const { return height_; }

    void fill(Area area, Color back);
    void tint(Area area, Color color, double amount); // blends what is there already
    void write(int x, int y, const std::string &text, Color fore, bool bold = false, int max_width = 10000);
    void outline(Area area, Color color); // rounded frame

    // Puts the picture of a chess piece on top of the characters in this area.
    // Pictures last for one frame, like everything else that is drawn.
    void place_piece(Area area, char piece, Color back);
    void remove_pieces(Area area); // those that touch the area
    void start_frame() { pieces_.clear(); }

    // Which kind of images to use, and the size of one character in dots
    void set_images(Images images, double cell_width, double cell_height);

    // Sends only what changed since the last call
    void show(int fd, bool true_color);
    void redraw_everything() { shown_.clear(); }

    static int columns(const std::string &text);

private:
    struct Cell
    {
        uint32_t glyph = ' ';
        Color fore, back;
        bool bold = false;
        bool operator==(const Cell &other) const
        {
            return glyph == other.glyph && fore == other.fore && back == other.back && bold == other.bold;
        }
    };
    struct Piece
    {
        Area area;
        char piece;
        Color back;
        bool operator==(const Piece &other) const
        {
            return area.x == other.area.x && area.y == other.area.y && area.w == other.area.w && area.h == other.area.h &&
                   piece == other.piece && back == other.back;
        }
    };
    void show_kitty_pieces(std::string &out);
    void show_iterm_pieces(std::string &out);
    void show_sixel_pieces(std::string &out);

    int width_ = 0, height_ = 0;
    std::vector<Cell> cells_, shown_;
    Images images_ = Images::none;
    double cell_width_ = 10, cell_height_ = 20;
    std::vector<Piece> pieces_, shown_pieces_;
    std::string sent_; // pieces whose image the terminal already has
    double sent_shape_ = 0;
};

enum Key : uint32_t
{
    key_none = 0,
    key_tab = 9,
    key_enter = 13,
    key_escape = 27,
    key_backspace = 127,
    key_up = 0x200000, // after the last Unicode character
    key_down,
    key_left,
    key_right,
    key_home,
    key_end,
    key_page_up,
    key_page_down,
    key_delete,
    key_back_tab,
};

struct Event
{
    enum Kind { key, paste, click, move, wheel, resize, hang_up, kitty_images, abilities, cell_size } kind = key;
    uint32_t code = key_none; // for keys: a Key or a character
    bool ctrl = false;
    int x = 0, y = 0;         // for the mouse; width and height for cell_size
    bool sixel = false;       // for abilities, the terminal's answer to "what can you do?"
    int direction = 0;        // wheel: -1 up, 1 down
    std::string text;         // pasted text
};

// Turns the bytes a terminal sends into events
class KeyReader
{
public:
    void feed(const std::string &bytes, std::vector<Event> &events);
    // A lone Escape byte may be the start of a longer key, until some time passed
    bool waiting() const { return !pending_.empty() && !in_paste_; }
    void give_up_waiting(std::vector<Event> &events);

private:
    size_t sequence(size_t at, std::vector<Event> &events);
    std::string pending_;
    bool in_paste_ = false;
};

// Puts the terminal into full screen mode and restores it in the end
class Terminal
{
public:
    Terminal();
    ~Terminal();
    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;

    bool true_color() const { return true_color_; }
    Images images() const { return images_; }
    // VS Code can show images, but only when its user turned them on
    bool images_turned_off() const { return in_vscode_ && answered_ && images_ == Images::none; }
    void size(int *width, int *height, double *cell_width, double *cell_height) const;

    // Waits for keys, the mouse, a signal or data on extra_fd (then *extra_ready is set).
    // A negative timeout waits forever.
    std::vector<Event> wait(int timeout_ms, int extra_fd, bool *extra_ready);

private:
    termios saved_{};
    KeyReader reader_;
    bool true_color_ = true;
    Images images_ = Images::none;
    bool in_vscode_ = false, asked_ = false, answered_ = false;
    int cell_width_ = 0, cell_height_ = 0; // as the terminal told us
};
