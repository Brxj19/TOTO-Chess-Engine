// The commands of the "toto" program that print and exit, and the plain text game.
#pragma once

#include <string>
#include <vector>

// Each returns the exit code of the program: 0 fine, 1 failed, 2 used wrongly
int run_command(const std::string &program_path, const std::string &name, const std::vector<std::string> &arguments);
void print_help();

// Reads a whole file. False when it can't be read.
bool read_file(const std::string &path, std::string *text);
