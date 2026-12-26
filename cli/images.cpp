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

} // namespace

std::string piece_png(char piece, double shape, const Color *back)
{
    const PieceImage *image = piece_images;
    while (image->piece != piece) image++;
    std::string dots;
    for (int i = 0; i < image->length; i += 2) dots.append(image->runs[i], static_cast<char>(image->runs[i + 1]));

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
