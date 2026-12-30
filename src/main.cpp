// shellm: run llama-cli and render its markdown.
#include "platform.hpp"
#include "render.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

const char * USAGE =
    "shellm " PX_VERSION " - markdown rendering for llama.cpp in the terminal\n\n"
    "usage:\n"
    "  shellm <command> [args...]    e.g. shellm llama-cli -m model.gguf\n"
    "  shellm --render [file.md]     render a saved file (or stdin)\n"
    "  shellm --help | --version\n";

int render_file(const char * path) {
    std::ifstream file;
    if (path) {
        file.open(path, std::ios::binary);
        if (!file) {
            std::fprintf(stderr, "shellm: cannot open %s\n", path);
            return 1;
        }
    }
    std::istream & in = path ? file : std::cin;
    std::string md((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int rows = 24, cols = 80;
    platform::terminal_size(rows, cols);
    for (auto & line : render_markdown(md, cols - 1)) std::puts(line.c_str());
    return 0;
}

int dispatch(int argc, char ** argv) {
    if (argc < 2) {
        std::fputs(USAGE, stderr);
        return 2;
    }
    std::string first = argv[1];
    if (first == "-h" || first == "--help") { std::fputs(USAGE, stdout); return 0; }
    if (first == "--version") { std::puts("shellm " PX_VERSION); return 0; }
    if (first == "--render") return render_file(argc > 2 ? argv[2] : nullptr);
    return platform::run(argv + 1);
}

}  // namespace

int main(int argc, char ** argv) {
    platform::setup();
    int code = dispatch(argc, argv);
    std::fflush(stdout);
    platform::restore();
    return code;
}
