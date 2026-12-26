// Pictures of the chess pieces for terminals that can show images.
#pragma once

#include "terminal.hpp"

#include <string>

// A PNG file with one piece in the middle. "shape" is width / height of the area it has to fill.
// Without "back" everything around the piece is transparent.
std::string piece_png(char piece, double shape, const Color *back);

// The same as sixel graphics, which older terminals know. The size is in dots of the screen.
std::string piece_sixel(char piece, int width, int height, Color back);

std::string base64(const std::string &data);
