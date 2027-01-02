// Settings in a small binary file:
//   "SHLM", a format version byte, then one record per setting:
//   tag (1 byte), length (2 bytes, low byte first), value (length bytes).
// New settings get new tags; a reader skips tags it does not know.
#include "config.hpp"

#include <system_error>

namespace {

const std::string HEADER = std::string("SHLM") + '\x01';
enum Tag : unsigned char { LLM_RUNTIME = 1, SHOW_THINKING = 2, SHOW_EMOJI = 3, SHOW_METRICS = 4, CTRL_ENTER = 5 };
constexpr int COLORS = 16;  // plus the Element number

void put(std::string & out, int tag, const std::string & value) {
    out += static_cast<char>(tag);
    out += static_cast<char>(value.size() & 0xff);
    out += static_cast<char>((value.size() >> 8) & 0xff);
    out += value;
}

std::string flag(bool on) { return std::string(1, on ? 1 : 0); }

}  // namespace

std::FILE * open_file(const std::filesystem::path & file, bool writing) {
#ifdef _WIN32
    return _wfopen(file.c_str(), writing ? L"wb" : L"rb");
#else
    return std::fopen(file.c_str(), writing ? "wb" : "rb");
#endif
}

std::string read_all(std::FILE * file) {
    std::string data;
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, file)) > 0;) data.append(buf, n);
    return data;
}

Config load_config(const std::filesystem::path & file) {
    Config config;
    std::FILE * in = open_file(file, false);
    if (!in) return config;
    std::string data = read_all(in);
    std::fclose(in);
    if (data.compare(0, HEADER.size(), HEADER) != 0) {
        std::fputs("shellm: the config file is not readable, using defaults\n", stderr);
        return config;
    }
    for (size_t i = HEADER.size(); i + 3 <= data.size();) {
        auto byte = [&](size_t at) { return static_cast<int>(static_cast<unsigned char>(data[at])); };
        int tag = byte(i);
        size_t length = static_cast<size_t>(byte(i + 1) | (byte(i + 2) << 8));
        i += 3;
        if (length > data.size() - i) break;  // cut short
        if (tag == LLM_RUNTIME) config.llm_runtime = data.substr(i, length);
        if (tag == SHOW_THINKING && length == 1) config.show_thinking = data[i] != 0;
        if (tag == SHOW_EMOJI && length == 1) config.theme.emoji = data[i] != 0;
        if (tag == SHOW_METRICS && length == 1) config.show_metrics = data[i] != 0;
        if (tag == CTRL_ENTER && length == 1) config.ctrl_enter = data[i] != 0;
        if (tag >= COLORS && tag < COLORS + ELEMENTS && length == 3)
            config.theme.color[tag - COLORS] = (byte(i) << 16) | (byte(i + 1) << 8) | byte(i + 2);
        i += length;
    }
    return config;
}

bool save_config(const std::filesystem::path & file, const Config & config) {
    std::string data = HEADER;
    put(data, LLM_RUNTIME, config.llm_runtime);
    put(data, SHOW_THINKING, flag(config.show_thinking));
    put(data, SHOW_EMOJI, flag(config.theme.emoji));
    put(data, SHOW_METRICS, flag(config.show_metrics));
    put(data, CTRL_ENTER, flag(config.ctrl_enter));
    for (int e = 0; e < ELEMENTS; ++e) {
        int c = config.theme.color[e];
        if (c >= 0) put(data, COLORS + e, {static_cast<char>(c >> 16), static_cast<char>(c >> 8), static_cast<char>(c)});
    }

    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::filesystem::path draft = file;
    draft += ".tmp";  // written first, so a crash cannot leave half a config
    std::FILE * out = open_file(draft, true);
    if (!out) return false;
    bool written = std::fwrite(data.data(), 1, data.size(), out) == data.size();
    if (std::fclose(out) != 0 || !written) return false;
    std::filesystem::rename(draft, file, error);
    if (error) {  // some runtimes will not rename over an existing file
        std::filesystem::remove(file, error);
        std::filesystem::rename(draft, file, error);
    }
    return !error;
}
