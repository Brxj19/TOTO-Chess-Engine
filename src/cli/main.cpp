// "toto": play and analyse chess in the terminal with the TCE engine.
#include "commands.hpp"
#include "version.h"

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

    if (arguments.empty() || arguments[0] == "help" || arguments[0] == "--help" || arguments[0] == "-h")
    {
        print_help();
        return 0;
    }
    if (arguments[0] == "version" || arguments[0] == "--version")
    {
        std::cout << "TOTO " << TOTO_VERSION << " (" << TOTO_COMMIT << ")\n";
        return 0;
    }
    return run_command(program, arguments[0], {arguments.begin() + 1, arguments.end()});
}
