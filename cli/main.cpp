// "toto": play and analyse chess in the terminal with the TCE engine.
#include "commands.hpp"
#include "tui.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace {

// Real place of this program: it may be started through PATH or a link
std::string program_path(const char *typed)
{
    char path[4096];
#ifdef __APPLE__
    char raw[4096];
    uint32_t size = sizeof(raw);
    if (_NSGetExecutablePath(raw, &size) == 0 && realpath(raw, path)) return path;
#else
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length > 0) return std::string(path, static_cast<size_t>(length));
#endif
    return typed;
}

} // namespace

int main(int argc, char **argv)
{
    std::string program = program_path(argv[0]);
    std::vector<std::string> arguments(argv + 1, argv + argc);

    if (!arguments.empty())
    {
        std::string first = arguments[0];
        if (first == "help" || first == "--help" || first == "-h")
        {
            print_help();
            return 0;
        }
        bool is_file = first.size() > 4 && first.substr(first.size() - 4) == ".pgn";
        if (!is_file || arguments.size() > 1) return run_command(program, first, {arguments.begin() + 1, arguments.end()});
    }
    return run_tui(program, arguments.empty() ? "" : arguments[0]);
}
