#pragma once
#include "theme.hpp"

#include <cstdio>
#include <filesystem>
#include <string>

struct Config {
    std::string llm_runtime;  // run when shellm is given only that program's flags
    bool show_thinking = true;
    bool show_metrics = true;  // llama-cli's "[ Prompt: ... | Generation: ... ]" line
    bool ctrl_enter = false;   // Enter makes a new line, Ctrl+Enter sends
    Theme theme;
};

std::FILE * open_file(const std::filesystem::path & file, bool writing);
std::string read_all(std::FILE * file);
Config load_config(const std::filesystem::path & file);  // defaults if there is no file
bool save_config(const std::filesystem::path & file, const Config & config);
