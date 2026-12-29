// Windows: llama-cli writes to stdout here, so a pipe captures it. The keyboard stays
// connected to llama-cli, which uses plain line input when its output is piped.
#include "platform.hpp"
#include "filter.hpp"

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <string>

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

// our command line without "project_x", so the user's quoting and Unicode survive
std::wstring child_command_line() {
    const wchar_t * p = GetCommandLineW();
    if (*p == L'"') {
        for (++p; *p && *p != L'"'; ++p) {}
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

bool is_llama_chat(const std::string & program) {
    std::string name = program.substr(program.find_last_of("/\\") + 1);
    for (char & c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) name.resize(name.size() - 4);
    return name == "llama-cli" || name == "llama-completion" || name == "llama";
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

bool terminal_size(int & rows, int & cols) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) return false;
    rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    cols = info.srWindow.Right - info.srWindow.Left + 1;
    return true;
}

int run(char ** cmd) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    bool interactive = g_in_console && g_out_console;  // otherwise stay out of the way

    std::wstring command = child_command_line();
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    HANDLE read_end = nullptr, write_end = nullptr;

    if (interactive) {
        SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
            std::fprintf(stderr, "project_x: cannot create a pipe (error %lu)\n", GetLastError());
            return 1;
        }
        SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in;
        si.hStdOutput = write_end;
        si.hStdError = write_end;
        // colours mark where answers start, and llama-cli turns them off for a pipe
        if (is_llama_chat(cmd[0])) {
            command += L" --color on";
            std::puts("project_x: starting, loading the model may take a while...");
            std::fflush(stdout);
        }
    }

    if (!CreateProcessW(nullptr, &command[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "project_x: cannot run %s (error %lu)\n", cmd[0], GetLastError());
        if (interactive) {
            CloseHandle(read_end);
            CloseHandle(write_end);
        }
        return 127;
    }
    SetConsoleCtrlHandler(ignore_ctrl, TRUE);  // after CreateProcess, so it is not inherited

    if (interactive) {
        CloseHandle(write_end);  // so that ReadFile fails once the child exits
        Filter filter;
        filter.set_external_echo();
        char buf[8192];
        DWORD n = 0;
        while (ReadFile(read_end, buf, sizeof buf, &n, nullptr)) {
            int rows = 24, cols = 80;
            terminal_size(rows, cols);
            filter.resize(rows, cols);
            write_all(out, filter.feed({buf, n}));
        }
        write_all(out, filter.finish() + "\x1b[0m");
        CloseHandle(read_end);
    }

    DWORD code = 1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

}  // namespace platform
