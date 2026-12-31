// Settings in a small binary file:
//   "SHLM", a format version byte, then one record per setting:
//   tag (1 byte), length (2 bytes, low byte first), value (length bytes).
// New settings get new tags; a reader skips tags it does not know.
#include "config.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>

namespace {

const std::string HEADER = std::string("SHLM") + '\x01';
enum Tag : unsigned char { LLM_RUNTIME = 1, SHOW_THINKING = 2 };

void put(std::string & out, Tag tag, const std::string & value) {
    out += static_cast<char>(tag);
    out += static_cast<char>(value.size() & 0xff);
    out += static_cast<char>((value.size() >> 8) & 0xff);
    out += value;
}

}  // namespace

Config load_config(const std::filesystem::path & file) {
    Config config;
    std::ifstream in(file, std::ios::binary);
    if (!in) return config;
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.compare(0, HEADER.size(), HEADER) != 0) {
        std::fputs("shellm: the config file is not readable, using defaults\n", stderr);
        return config;
    }
    for (size_t i = HEADER.size(); i + 3 <= data.size();) {
        unsigned char tag = static_cast<unsigned char>(data[i]);
        size_t length = static_cast<unsigned char>(data[i + 1]) |
                        (static_cast<size_t>(static_cast<unsigned char>(data[i + 2])) << 8);
        i += 3;
        if (length > data.size() - i) break;  // cut short
        if (tag == LLM_RUNTIME) config.llm_runtime = data.substr(i, length);
        if (tag == SHOW_THINKING && length == 1) config.show_thinking = data[i] != 0;
        i += length;
    }
    return config;
}

bool save_config(const std::filesystem::path & file, const Config & config) {
    std::string data = HEADER;
    put(data, LLM_RUNTIME, config.llm_runtime);
    put(data, SHOW_THINKING, std::string(1, config.show_thinking ? 1 : 0));

    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::filesystem::path draft = file;
    draft += ".tmp";  // written first, so a crash cannot leave half a config
    {
        std::ofstream out(draft, std::ios::binary);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out.flush()) return false;
    }
    std::filesystem::rename(draft, file, error);
    if (error) {  // some runtimes will not rename over an existing file
        std::filesystem::remove(file, error);
        std::filesystem::rename(draft, file, error);
    }
    return !error;
}
