// shellm: run llama-cli and render its markdown.
#include "config.hpp"
#include "platform.hpp"
#include "render.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

const char * USAGE =
    "shellm " PX_VERSION " - markdown rendering for llama.cpp in the terminal\n\n"
    "usage:\n"
    "  shellm [settings] <command> [args...]   e.g. shellm llama-cli -m model.gguf\n"
    "  shellm [settings] -m model.gguf ...     uses the default runtime\n"
    "  shellm --render [file.md]               render a saved file (or stdin)\n"
    "  shellm --config | --help | --version\n\n"
    "settings (saved for next time):\n"
    "  --def_llm_runtime <program>             what to run when no command is named\n"
    "  --show_thinking <t|f>                   f hides reasoning behind a spinner\n";

int fail(const std::string & message) {
    std::fprintf(stderr, "shellm: %s\n", message.c_str());
    return 2;
}

void print_config(const Config & config) {
    std::printf("llm_runtime    %s\nshow_thinking  %s\nfile           %s\n",
                config.llm_runtime.empty() ? "(not set)" : config.llm_runtime.c_str(),
                config.show_thinking ? "true" : "false", platform::config_file().u8string().c_str());
}

int render_file(const std::string & path) {
    std::ifstream file;
    if (!path.empty()) {
        file.open(std::filesystem::u8path(path), std::ios::binary);
        if (!file) return fail("cannot open " + path);
    }
    std::istream & in = path.empty() ? std::cin : file;
    std::string md((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int rows = 24, cols = 80;
    platform::terminal_size(rows, cols);
    for (auto & line : render_markdown(md, cols - 1)) std::puts(line.c_str());
    return 0;
}

int dispatch(const std::vector<std::string> & args) {
    Config config = load_config(platform::config_file());

    size_t i = 1;  // settings come first and are saved
    for (; i < args.size() && (args[i] == "--def_llm_runtime" || args[i] == "--show_thinking"); i += 2) {
        if (i + 1 >= args.size()) return fail(args[i] + " needs a value");
        const std::string & value = args[i + 1];
        if (args[i] == "--def_llm_runtime") {
            config.llm_runtime = value;
        } else if (value == "t" || value == "true") {
            config.show_thinking = true;
        } else if (value == "f" || value == "false") {
            config.show_thinking = false;
        } else {
            return fail("--show_thinking takes t, true, f or false");
        }
    }
    if (i > 1 && !save_config(platform::config_file(), config)) return fail("could not save the config file");

    if (i >= args.size()) {
        if (i > 1) {
            print_config(config);
            return 0;
        }
        std::fputs(USAGE, stderr);
        return 2;
    }
    const std::string & first = args[i];
    if (first == "-h" || first == "--help") { std::fputs(USAGE, stdout); return 0; }
    if (first == "--version") { std::puts("shellm " PX_VERSION); return 0; }
    if (first == "--config") { print_config(config); return 0; }
    if (first == "--render") return render_file(i + 1 < args.size() ? args[i + 1] : "");

    platform::Launch launch;
    launch.own_options = static_cast<int>(i - 1);
    launch.show_thinking = config.show_thinking;
    if (first[0] == '-') {  // only flags: they belong to the default runtime
        if (config.llm_runtime.empty())
            return fail("no default runtime yet; set one with: shellm --def_llm_runtime llama-cli");
        launch.default_runtime = true;
        launch.command.push_back(config.llm_runtime);
    }
    launch.command.insert(launch.command.end(), args.begin() + static_cast<std::ptrdiff_t>(i), args.end());
    return platform::run(launch);
}

}  // namespace

int main(int argc, char ** argv) {
    platform::setup();
    int code = dispatch(platform::arguments(argc, argv));
    std::fflush(stdout);
    platform::restore();
    return code;
}
