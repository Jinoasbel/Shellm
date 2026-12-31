#pragma once
#include <filesystem>
#include <string>
#include <vector>

// The operating-system specific part: platform_posix.cpp or platform_windows.cpp.
namespace platform {

struct Launch {
    std::vector<std::string> command;  // program and arguments, UTF-8
    int own_options = 0;               // shellm's own words ahead of the command
    bool default_runtime = false;      // command[0] came from the config file
    bool show_thinking = true;
};

void setup();    // UTF-8 support for the terminal
void restore();  // undo setup()
std::vector<std::string> arguments(int argc, char ** argv);  // as UTF-8
std::filesystem::path config_file();
bool terminal_size(int & rows, int & cols);
int run(const Launch & launch);  // run it, rendering its markdown; returns its exit code

}
