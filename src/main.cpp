// shellm: run llama-cli and render its markdown.
#include "config.hpp"
#include "platform.hpp"
#include "render.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

const char * USAGE =
    "shellm " PX_VERSION " - markdown rendering for llama.cpp in the terminal\n\n"
    "usage:\n"
    "  shellm [settings] <command> [args...]   e.g. shellm llama-cli -m model.gguf\n"
    "  shellm [settings] -m model.gguf ...     uses the default runtime\n"
    "  shellm --render [file.md]               render a saved file (or stdin)\n"
    "  shellm --show_colors [colour]           list colour names, or preview one\n"
    "  shellm --config | --help | --version\n\n"
    "settings (saved for next time; t or f for the switches):\n"
    "  --def_llm_runtime <program>             what to run when no command is named\n"
    "  --show_thinking <t|f>                   f hides reasoning behind a spinner\n"
    "  --show_emoji <t|f>                      f removes emoji from answers\n"
    "  --show_runtime_metrics <t|f>            f hides the [ Prompt | Generation ] line\n"
    "  --enable_ctrl_enter [t|f]               Enter makes a new line, Ctrl+Enter sends\n"
    "  --ch1 ... --ch6 <colour>                headings\n"
    "  --cp --cb --ci --ccode --cpre --ca      paragraph, bold, italic, code, code block, link\n"
    "  --cli --cquote --ctable <colour>        list marker, quote bar, table border\n\n"
    "A colour is a name, hex such as ff8800, or 'default'.\n\n"
    "at the prompt: Shift+Enter (or Ctrl+J) makes a new line, /cls clears the screen\n";

const struct { const char * name; int rgb; } COLOURS[] = {
    {"black", 0x000000},  {"white", 0xffffff},  {"gray", 0x808080},   {"silver", 0xc0c0c0}, {"red", 0xff0000},
    {"maroon", 0x800000}, {"orange", 0xffa500}, {"gold", 0xffd700},   {"yellow", 0xffff00}, {"olive", 0x808000},
    {"lime", 0x00ff00},   {"green", 0x008000},  {"teal", 0x008080},   {"cyan", 0x00ffff},   {"skyblue", 0x87ceeb},
    {"blue", 0x0000ff},   {"navy", 0x000080},   {"indigo", 0x4b0082}, {"purple", 0x800080}, {"violet", 0xee82ee},
    {"magenta", 0xff00ff}, {"pink", 0xffc0cb},  {"coral", 0xff7f50},  {"salmon", 0xfa8072}, {"brown", 0xa52a2a}};

// a colour name, or 3, 4, 6 or 8 hex digits (# optional, alpha ignored); -1 for "default"
bool parse_colour(std::string text, int & rgb) {
    for (char & c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (text == "default") { rgb = -1; return true; }
    for (auto & colour : COLOURS)
        if (text == colour.name) { rgb = colour.rgb; return true; }
    if (text.compare(0, 1, "#") == 0) text.erase(0, 1);
    if (text.compare(0, 2, "0x") == 0) text.erase(0, 2);
    size_t n = text.size();
    if ((n != 3 && n != 4 && n != 6 && n != 8) || text.find_first_not_of("0123456789abcdef") != std::string::npos)
        return false;
    if (n <= 4) text = {text[0], text[0], text[1], text[1], text[2], text[2]};
    rgb = static_cast<int>(std::strtol(text.substr(0, 6).c_str(), nullptr, 16));
    return true;
}

// the name in its own colour, then a swatch that stays visible even for black
void show_colour(const std::string & name, int rgb) {
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    int ink = r * 3 + g * 6 + b > 1280 ? 0 : 255;  // black text on light, white on dark
    std::printf("\x1b[38;2;%d;%d;%dm%-10s #%06x\x1b[0m  \x1b[48;2;%d;%d;%d;38;2;%d;%d;%dm %-9s \x1b[0m\n", r, g, b,
                name.c_str(), rgb, r, g, b, ink, ink, ink, name.c_str());
}

int fail(const std::string & message) {
    std::fprintf(stderr, "shellm: %s\n", message.c_str());
    return 2;
}

void print_config(const Config & config) {
    auto yes = [](bool on) { return on ? "true" : "false"; };
    std::printf("llm_runtime           %s\nshow_thinking         %s\nshow_emoji            %s\n"
                "show_runtime_metrics  %s\nenable_ctrl_enter     %s\n",
                config.llm_runtime.empty() ? "(not set)" : config.llm_runtime.c_str(), yes(config.show_thinking),
                yes(config.theme.emoji), yes(config.show_metrics), yes(config.ctrl_enter));
    for (int e = 0; e < ELEMENTS; ++e) {
        int c = config.theme.color[e];
        if (c >= 0)
            std::printf("c%-21s\x1b[38;2;%d;%d;%dm#%06x\x1b[0m\n", ELEMENT_NAMES[e], c >> 16, (c >> 8) & 255, c & 255, c);
    }
    std::printf("file                  %s\n", platform::config_file().u8string().c_str());
}

// applies one setting; returns an error message, or "" when it worked
std::string apply(Config & config, const std::string & name, const std::string & value) {
    bool * flag = name == "--show_thinking" ? &config.show_thinking
                  : name == "--show_emoji" ? &config.theme.emoji
                  : name == "--show_runtime_metrics" ? &config.show_metrics
                  : name == "--enable_ctrl_enter" ? &config.ctrl_enter
                                                      : nullptr;
    if (flag) {
        if (value != "t" && value != "true" && value != "f" && value != "false")
            return name + " takes t, true, f or false";
        *flag = value[0] == 't';
        return "";
    }
    if (name == "--def_llm_runtime") {
        config.llm_runtime = value;
        return "";
    }
    for (int e = 0; e < ELEMENTS; ++e)
        if (name.substr(3) == ELEMENT_NAMES[e])
            return parse_colour(value, config.theme.color[e]) ? "" : "unknown colour '" + value + "', see --show_colors";
    return "unknown setting " + name;
}

bool is_setting(const std::string & word) {
    if (word == "--def_llm_runtime" || word == "--show_thinking" || word == "--show_emoji" ||
        word == "--show_runtime_metrics" || word == "--enable_ctrl_enter")
        return true;
    for (const char * element : ELEMENT_NAMES)
        if (word == std::string("--c") + element) return true;
    return false;
}

int render_file(const std::string & path, const Theme & theme) {
    std::FILE * file = path.empty() ? stdin : open_file(std::filesystem::u8path(path), false);
    if (!file) return fail("cannot open " + path);
    std::string markdown = read_all(file);
    if (file != stdin) std::fclose(file);
    int rows = 24, cols = 80;
    platform::terminal_size(rows, cols);
    for (auto & line : render_markdown(markdown, cols - 1, theme)) std::puts(line.c_str());
    return 0;
}

int dispatch(const std::vector<std::string> & args) {
    Config config = load_config(platform::config_file());

    // shellm's own settings may stand anywhere; they are saved and taken off the command line
    platform::Launch launch;
    std::vector<std::string> words;
    for (size_t i = 1; i < args.size(); ++i) {
        if (!is_setting(args[i])) {
            words.push_back(args[i]);
            continue;
        }
        // --enable_ctrl_enter may stand alone; the others need a value
        bool alone = args[i] == "--enable_ctrl_enter";
        std::string value = i + 1 < args.size() ? args[i + 1] : "";
        bool has_value = i + 1 < args.size() &&
                         (!alone || value == "t" || value == "true" || value == "f" || value == "false");
        if (!has_value && !alone)
            return fail(args[i] + " needs a value (in PowerShell, quote a colour that starts with #)");
        std::string error = apply(config, args[i], has_value ? value : "t");
        if (!error.empty()) return fail(error);
        launch.dropped.push_back(i);
        if (has_value) launch.dropped.push_back(++i);
    }
    bool changed = !launch.dropped.empty();
    if (changed && !save_config(platform::config_file(), config)) return fail("could not save the config file");

    if (words.empty()) {
        if (changed) {
            print_config(config);
            return 0;
        }
        std::fputs(USAGE, stderr);
        return 2;
    }
    const std::string & first = words[0];
    if (first == "-h" || first == "--help") { std::fputs(USAGE, stdout); return 0; }
    if (first == "--version") { std::puts("shellm " PX_VERSION); return 0; }
    if (first == "--config") { print_config(config); return 0; }
    if (first == "--render") return render_file(words.size() > 1 ? words[1] : "", config.theme);
    if (first == "--show_colors") {
        int rgb = -1;
        if (words.size() == 1)
            for (auto & colour : COLOURS) show_colour(colour.name, colour.rgb);
        else if (parse_colour(words[1], rgb) && rgb >= 0)
            show_colour(words[1], rgb);
        else
            return fail("unknown colour '" + words[1] + "'");
        return 0;
    }

    launch.config = config;
    if (first[0] == '-') {  // only flags: they belong to the default runtime
        if (config.llm_runtime.empty())
            return fail("no default runtime yet; set one with: shellm --def_llm_runtime llama-cli");
        launch.default_runtime = true;
        launch.command.push_back(config.llm_runtime);
    }
    launch.command.insert(launch.command.end(), words.begin(), words.end());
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
