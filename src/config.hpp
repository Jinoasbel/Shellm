#pragma once
#include <filesystem>
#include <string>

struct Config {
    std::string llm_runtime;  // run when shellm is given only that program's flags
    bool show_thinking = true;
};

Config load_config(const std::filesystem::path & file);  // defaults if there is no file
bool save_config(const std::filesystem::path & file, const Config & config);
