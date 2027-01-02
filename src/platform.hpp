#pragma once
#include "config.hpp"

#include <cctype>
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

// llama programs that chat at a prompt: shellm edits their input
inline bool is_llama_chat(const std::string & program) {
    std::string name = program.substr(program.find_last_of("/\\") + 1);
    for (char & c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) name.resize(name.size() - 4);
    return name == "llama-cli" || name == "llama-completion" || name == "llama";
}

inline bool has_multiline_flag(const std::vector<std::string> & command) {
    for (auto & arg : command)
        if (arg == "-mli" || arg == "--multiline-input") return true;
    return false;
}

void setup();    // UTF-8 support for the terminal
void restore();  // undo setup()
std::vector<std::string> arguments(int argc, char ** argv);  // as UTF-8
std::filesystem::path config_file();
bool terminal_size(int & rows, int & cols);
int run(const Launch & launch);  // run it, rendering its markdown; returns its exit code

}
