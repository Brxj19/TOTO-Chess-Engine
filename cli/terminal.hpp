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
    int width_ = 0, height_ = 0;
    std::vector<Cell> cells_, shown_;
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
    enum Kind { key, paste, click, move, wheel, resize, hang_up } kind = key;
    uint32_t code = key_none; // for keys: a Key or a character
    bool ctrl = false;
    int x = 0, y = 0;         // for the mouse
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
    void size(int *width, int *height) const;

    // Waits for keys, the mouse, a signal or data on extra_fd (then *extra_ready is set).
    // A negative timeout waits forever.
    std::vector<Event> wait(int timeout_ms, int extra_fd, bool *extra_ready);

private:
    termios saved_{};
    KeyReader reader_;
    bool true_color_ = true;
};
