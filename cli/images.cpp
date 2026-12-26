#include "images.hpp"

#include "piece_images.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

void add_number(std::string &out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>(value >> shift);
}

uint32_t crc(const std::string &data)
{
    uint32_t value = 0xFFFFFFFFu;
    for (unsigned char byte : data)
    {
        value ^= byte;
        for (int bit = 0; bit < 8; bit++) value = value >> 1 ^ (value & 1 ? 0xEDB88320u : 0);
    }
    return ~value;
}

void add_chunk(std::string &png, const std::string &type, const std::string &content)
{
    add_number(png, static_cast<uint32_t>(content.size()));
    png += type + content;
    add_number(png, crc(type + content));
}

// The zlib format without real compression, which small pictures don't need
std::string stored(const std::string &data)
{
    std::string out = "\x78\x01";
    for (size_t at = 0; at < data.size();)
    {
        size_t length = std::min<size_t>(65535, data.size() - at);
        out += at + length == data.size() ? '\1' : '\0';
        for (size_t value : {length, ~length})
        {
            out += static_cast<char>(value & 0xFF);
            out += static_cast<char>(value >> 8 & 0xFF);
        }
        out.append(data, at, length);
        at += length;
    }
    uint32_t a = 1, b = 0;
    for (unsigned char byte : data)
    {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    add_number(out, b << 16 | a);
    return out;
}

// One byte for each dot: brightness in the high half, opacity in the low half
std::string piece_dots(char piece)
{
    const PieceImage *image = piece_images;
    while (image->piece != piece) image++;
    std::string dots;
    for (int i = 0; i < image->length; i += 2) dots.append(image->runs[i], static_cast<char>(image->runs[i + 1]));
    return dots;
}

} // namespace

std::string piece_png(char piece, double shape, const Color *back)
{
    std::string dots = piece_dots(piece);

    // empty space at the sides, or above and below, keeps the piece in proportion
    shape = std::clamp(shape, 0.25, 4.0);
    const int size = piece_image_size;
    int width = std::max(size, static_cast<int>(std::lround(size * shape)));
    int height = std::max(size, static_cast<int>(std::lround(size / shape)));
    int left = (width - size) / 2, top = (height - size) / 2;
    std::string rows;
    for (int y = 0; y < height; y++)
    {
        rows += '\0'; // no filter
        std::string row(static_cast<size_t>(width), '\0');
        if (y >= top && y < top + size)
            row.replace(static_cast<size_t>(left), static_cast<size_t>(size), dots, static_cast<size_t>((y - top) * size), static_cast<size_t>(size));
        rows += row;
    }

    // a dot (brightness and opacity) is used as an index into a table with all its possible colors
    std::string colors, opacity;
    for (int dot = 0; dot < 256; dot++)
    {
        uint8_t brightness = static_cast<uint8_t>((dot >> 4) * 17);
        Color color = {brightness, brightness, brightness};
        if (back) color = mix(*back, color, (dot & 15) / 15.0);
        for (uint8_t part : {color.r, color.g, color.b}) colors += static_cast<char>(part);
        opacity += static_cast<char>((dot & 15) * 17);
    }

    std::string header, png = "\x89PNG\r\n\x1a\n";
    add_number(header, static_cast<uint32_t>(width));
    add_number(header, static_cast<uint32_t>(height));
    header += std::string("\x08\x03\x00\x00\x00", 5); // 8 bits for each dot, colors from a table
    add_chunk(png, "IHDR", header);
    add_chunk(png, "PLTE", colors);
    if (!back) add_chunk(png, "tRNS", opacity);
    add_chunk(png, "IDAT", stored(rows));
    add_chunk(png, "IEND", "");
    return png;
}

std::string piece_sixel(char piece, int width, int height, Color back)
{
    const std::string dots = piece_dots(piece);
    const int size = std::max(1, std::min(width, height)), left = (width - size) / 2, top = (height - size) / 2;
    const double scale = static_cast<double>(piece_image_size) / size;

    // Each new dot is the average of the part of the picture that it covers. Colors are
    // steps of brightness and opacity again; 0 is left out, so the square stays visible.
    const int steps = 11;
    std::vector<int> colors(static_cast<size_t>(width * height), 0);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            double light = 0, opacity = 0;
            for (int from_y = static_cast<int>(y * scale); from_y < std::min<double>(piece_image_size, (y + 1) * scale); from_y++)
                for (int from_x = static_cast<int>(x * scale); from_x < std::min<double>(piece_image_size, (x + 1) * scale); from_x++)
                {
                    double part = (std::min<double>(from_x + 1, (x + 1) * scale) - std::max<double>(from_x, x * scale)) *
                                  (std::min<double>(from_y + 1, (y + 1) * scale) - std::max<double>(from_y, y * scale)) / (scale * scale);
                    int dot = static_cast<unsigned char>(dots[static_cast<size_t>(from_y * piece_image_size + from_x)]);
                    opacity += part * (dot & 15) / 15;
                    light += part * (dot & 15) / 15 * (dot >> 4) / 15;
                }
            int solid = static_cast<int>(std::lround(opacity * (steps - 1)));
            if (solid > 0)
                colors[static_cast<size_t>((top + y) * width + left + x)] = solid * steps + static_cast<int>(std::lround(light / opacity * (steps - 1)));
        }

    std::string out = "\x1bP0;1;0q\"1;1;" + std::to_string(width) + ";" + std::to_string(height);
    std::vector<bool> used(static_cast<size_t>(steps * steps), false);
    for (int color : colors) used[static_cast<size_t>(color)] = true;
    for (int color = 1; color < steps * steps; color++)
    {
        if (!used[static_cast<size_t>(color)]) continue;
        uint8_t brightness = static_cast<uint8_t>(color % steps * 255 / (steps - 1));
        Color mixed = mix(back, {brightness, brightness, brightness}, static_cast<double>(color / steps) / (steps - 1));
        out += "#" + std::to_string(color) + ";2";
        for (uint8_t part : {mixed.r, mixed.g, mixed.b}) out += ";" + std::to_string((part * 100 + 127) / 255);
    }

    // rows of six dots; every color of a row is drawn on its own
    for (int y = 0; y < height; y += 6)
    {
        std::vector<bool> here(used.size(), false);
        for (int at = y * width; at < std::min(height, y + 6) * width; at++) here[static_cast<size_t>(colors[static_cast<size_t>(at)])] = true;
        for (int color = 1; color < steps * steps; color++)
        {
            if (!here[static_cast<size_t>(color)]) continue;
            out += "#" + std::to_string(color);
            char last = 0;
            int count = 0;
            auto flush = [&] {
                if (count > 3) out += "!" + std::to_string(count) + last;
                else out.append(static_cast<size_t>(count), last);
            };
            for (int x = 0; x < width; x++)
            {
                int bits = 0;
                for (int row = 0; row < 6 && y + row < height; row++)
                    if (colors[static_cast<size_t>((y + row) * width + x)] == color) bits |= 1 << row;
                char sixel = static_cast<char>('?' + bits);
                if (sixel != last)
                {
                    flush();
                    last = sixel;
                    count = 0;
                }
                count++;
            }
            if (last != '?') flush();
            out += '$'; // back to the start of the row
        }
        if (y + 6 < height) out += '-';
    }
    return out + "\x1b\\";
}

std::string base64(const std::string &data)
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t at = 0; at < data.size(); at += 3)
    {
        uint32_t group = 0;
        for (size_t i = 0; i < 3; i++) group = group << 8 | (at + i < data.size() ? static_cast<unsigned char>(data[at + i]) : 0);
        for (size_t i = 0; i < 4; i++) out += at + i <= data.size() ? letters[group >> (18 - 6 * i) & 63] : '=';
    }
    return out;
}
