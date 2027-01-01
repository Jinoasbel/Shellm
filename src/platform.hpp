#pragma once
#include "config.hpp"

#include <filesystem>
#include <string>
#include <vector>

// The operating-system specific part: platform_posix.cpp or platform_windows.cpp.
namespace platform {

struct Launch {
    std::vector<std::string> command;  // program and arguments, UTF-8
    std::vector<size_t> dropped;       // positions of shellm's own words on its command line
    bool default_runtime = false;      // command[0] came from the config file
    Config config;
};

void setup();    // UTF-8 support for the terminal
void restore();  // undo setup()
std::vector<std::string> arguments(int argc, char ** argv);  // as UTF-8
std::filesystem::path config_file();
bool terminal_size(int & rows, int & cols);
int run(const Launch & launch);  // run it, rendering its markdown; returns its exit code

}
