// Windows: llama-cli writes to stdout here, so a pipe captures it. Its input is a pipe too:
// shellm reads each line at the prompt, handles /cls, and passes the rest on.
#include "platform.hpp"
#include "filter.hpp"
#include "render.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace platform {
namespace {

DWORD g_in_mode = 0, g_out_mode = 0;
UINT g_code_page = 0;
bool g_in_console = false, g_out_console = false;

// Ctrl+C belongs to llama-cli (stop the answer, or exit), so the wrapper ignores it
BOOL WINAPI ignore_ctrl(DWORD type) { return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT; }

void write_all(HANDLE handle, const std::string & s) {
    for (size_t off = 0; off < s.size();) {
        DWORD n = 0;
        if (!WriteFile(handle, s.data() + off, static_cast<DWORD>(s.size() - off), &n, nullptr) || n == 0) return;
        off += n;
    }
}

// the command line split into words exactly as typed, quotes included
std::vector<std::wstring> raw_words() {
    std::vector<std::wstring> words;
    for (const wchar_t * p = GetCommandLineW(); *p;) {
        const wchar_t * start = p;
        bool quoted = false;
        for (size_t slashes = 0; *p && (quoted || (*p != L' ' && *p != L'\t')); ++p) {
            if (*p == L'"' && slashes % 2 == 0) quoted = !quoted;
            slashes = *p == L'\\' ? slashes + 1 : 0;
        }
        words.emplace_back(start, p);
        while (*p == L' ' || *p == L'\t') ++p;
    }
    return words;
}

std::string to_utf8(const std::wstring & s) {
    if (s.empty()) return "";
    int size = static_cast<int>(s.size());
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), size, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), size, &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring to_wide(const std::string & s) {
    if (s.empty()) return L"";
    int size = static_cast<int>(s.size());
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), size, nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), size, &out[0], n);
    return out;
}

std::wstring environment(const wchar_t * name) {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetEnvironmentVariableW(name, buf.data(), static_cast<DWORD>(buf.size()));
    return std::wstring(buf.data(), n < buf.size() ? n : 0);
}

bool is_llama_chat(const std::string & program) {
    std::string name = program.substr(program.find_last_of("/\\") + 1);
    for (char & c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) name.resize(name.size() - 4);
    return name == "llama-cli" || name == "llama-completion" || name == "llama";
}

// one line typed at the console; false on Ctrl+C or Ctrl+Z
bool read_line(std::wstring & line) {
    std::vector<wchar_t> buf(32768);
    line.clear();
    while (line.empty() || line.back() != L'\n') {
        DWORD n = 0;
        if (!ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) || n == 0)
            return false;
        line.append(buf.data(), n);
    }
    while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r')) line.pop_back();
    return line.empty() || line[0] != L'\x1a';
}

// send one message to llama-cli; false when the input has ended
bool send_message(HANDLE child, HANDLE out, bool multiline) {
    std::wstring line;
    for (bool more = false, first = true;;) {
        if (!read_line(line)) return false;
        if (!more && line == L"/cls") {
            write_all(out, "\x1b[H\x1b[2J\x1b[3J> ");
            continue;
        }
        // llama-cli takes a trailing \ or / as a key, not as text: remove it from the screen
        if (!line.empty() && (line.back() == L'\\' || line.back() == L'/')) {
            int rows = 24, cols = 80;
            terminal_size(rows, cols);
            int end = (first ? 2 : 0) + display_width(to_utf8(line));  // "> " precedes the first line
            write_all(out, "\x1b[A\x1b[" + std::to_string((end - 1) % cols + 1) + "G\x1b[K\x1b[B\r");
        }
        first = false;
        write_all(child, to_utf8(line) + "\n");
        // the same continuation rules as llama-cli: a trailing \ flips multiline mode, / ends it
        more = multiline;
        if (!line.empty() && line.back() == L'\\') more = !multiline;
        if (!line.empty() && line.back() == L'/') more = false;
        if (!more) return true;
    }
}

}  // namespace

void setup() {
    g_in_console = GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &g_in_mode) != 0;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    g_out_console = GetConsoleMode(out, &g_out_mode) != 0;
    if (g_out_console) {
        g_code_page = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleMode(out, g_out_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}

void restore() {
    if (g_in_console) SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_in_mode);
    if (g_out_console) {
        SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), g_out_mode);
        SetConsoleOutputCP(g_code_page);
    }
}

std::vector<std::string> arguments(int, char **) {
    int count = 0;
    wchar_t ** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> out;
    for (int i = 0; wide && i < count; ++i) out.push_back(to_utf8(wide[i]));
    if (wide) LocalFree(wide);
    return out;
}

std::filesystem::path config_file() {
    std::wstring file = environment(L"SHELLM_CONFIG");
    if (!file.empty()) return file;
    std::wstring base = environment(L"APPDATA");
    return std::filesystem::path(base.empty() ? L"." : base) / "shellm" / "config.bin";
}

bool terminal_size(int & rows, int & cols) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) return false;
    rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    cols = info.srWindow.Right - info.srWindow.Left + 1;
    return true;
}

int run(const Launch & launch) {
    const std::string & program = launch.command.front();
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    bool interactive = g_in_console && g_out_console;  // otherwise stay out of the way

    std::wstring command = launch.default_runtime ? L"\"" + to_wide(program) + L"\"" : L"";
    std::vector<std::wstring> words = raw_words();
    for (size_t i = 1; i < words.size(); ++i)
        if (std::find(launch.dropped.begin(), launch.dropped.end(), i) == launch.dropped.end())
            command += (command.empty() ? L"" : L" ") + words[i];
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    HANDLE read_end = nullptr, write_end = nullptr;
    HANDLE child_in = nullptr, keys = nullptr;  // two ends of llama-cli's input pipe
    bool chat = is_llama_chat(program);
    bool multiline = false;
    for (auto & arg : launch.command)
        if (arg == "-mli" || arg == "--multiline-input") multiline = true;

    if (interactive) {
        SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
            std::fprintf(stderr, "shellm: cannot create a pipe (error %lu)\n", GetLastError());
            return 1;
        }
        SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in;
        si.hStdOutput = write_end;
        si.hStdError = write_end;
        // colours mark where answers start, and llama-cli turns them off for a pipe
        if (chat) {
            if (!CreatePipe(&child_in, &keys, &sa, 0)) {
                std::fprintf(stderr, "shellm: cannot create a pipe (error %lu)\n", GetLastError());
                return 1;
            }
            SetHandleInformation(keys, HANDLE_FLAG_INHERIT, 0);
            si.hStdInput = child_in;
            SetConsoleMode(in, g_in_mode | ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
            command += L" --color on";
            std::puts("shellm: starting, loading the model may take a while...");
            std::fflush(stdout);
        }
    }

    if (!CreateProcessW(nullptr, &command[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "shellm: cannot run %s (error %lu)\n", program.c_str(), GetLastError());
        if (interactive) {
            CloseHandle(read_end);
            CloseHandle(write_end);
        }
        return 127;
    }
    SetConsoleCtrlHandler(ignore_ctrl, TRUE);  // after CreateProcess, so it is not inherited

    if (interactive) {
        CloseHandle(write_end);  // so that ReadFile fails once the child exits
        if (child_in) CloseHandle(child_in);
        Filter filter;
        filter.set_external_echo();
        filter.configure(launch.config);
        char buf[8192];
        DWORD n = 0;
        for (;;) {
            if (filter.waiting()) {  // do not block: a redraw or a spinner frame is due
                DWORD waiting = 0;
                if (!PeekNamedPipe(read_end, nullptr, 0, nullptr, &waiting, nullptr)) break;
                if (waiting == 0) {
                    write_all(out, filter.tick());
                    Sleep(10);
                    continue;
                }
            }
            if (!ReadFile(read_end, buf, sizeof buf, &n, nullptr)) break;
            int rows = 24, cols = 80;
            terminal_size(rows, cols);
            filter.resize(rows, cols);
            write_all(out, filter.feed({buf, n}));
            if (keys && filter.at_prompt()) {
                DWORD waiting = 0;
                Sleep(30);  // only read once llama-cli has nothing more to say
                if (PeekNamedPipe(read_end, nullptr, 0, nullptr, &waiting, nullptr) && waiting == 0) {
                    filter.input_sent();
                    if (!send_message(keys, out, multiline)) {
                        CloseHandle(keys);  // end of input: llama-cli exits
                        keys = nullptr;
                    }
                }
            }
        }
        write_all(out, filter.finish() + "\x1b[0m");
        CloseHandle(read_end);
        if (keys) CloseHandle(keys);
    }

    DWORD code = 1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

}  // namespace platform
