#pragma once

#include <string>

// Opens the full screen app, with a saved game when pgn_path is not empty.
// Returns the exit code of the program.
int run_tui(const std::string &program_path, const std::string &pgn_path);
