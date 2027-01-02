// Windows: llama-cli writes to stdout here, so a pipe captures it. Its input is a pipe too:
// shellm edits the message at the prompt, reading key events, and passes it on.
#include "platform.hpp"
#include "editor.hpp"
#include "filter.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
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

// is more text already waiting? then an Enter is part of a paste, not a key press
bool more_typed(HANDLE in) {
    Sleep(10);  // a paste arrives all at once; a person types far slower
    INPUT_RECORD records[32];
    DWORD n = 0;
    if (!PeekConsoleInputW(in, records, 32, &n)) return false;
    for (DWORD i = 0; i < n; ++i)
        if (records[i].EventType == KEY_EVENT && records[i].Event.KeyEvent.bKeyDown &&
            records[i].Event.KeyEvent.uChar.UnicodeChar != 0)
            return true;
    return false;
}

// the next key, with its modifiers; false if the console is gone
bool read_key(HANDLE in, Key & key) {
    wchar_t first_half = 0;  // emoji arrive as two halves
    static bool pasted_return = false;
    INPUT_RECORD record;
    DWORD n = 0;
    while (ReadConsoleInputW(in, &record, 1, &n) && n == 1) {
        if (record.EventType != KEY_EVENT) continue;
        const KEY_EVENT_RECORD & event = record.Event.KeyEvent;
        wchar_t c = event.uChar.UnicodeChar;
        if (!event.bKeyDown && !(event.wVirtualKeyCode == VK_MENU && c != 0)) continue;  // Alt+digits
        bool after_return = pasted_return;
        pasted_return = false;
        DWORD state = event.dwControlKeyState;
        key = Key();
        key.shift = (state & SHIFT_PRESSED) != 0;
        key.ctrl = (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        key.alt = (state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
        auto is = [&key](Key::Kind kind) {
            key.kind = kind;
            return true;
        };
        if (event.wVirtualKeyCode == VK_RETURN || c == L'\r') {
            if (!key.shift && !key.ctrl && !key.alt && more_typed(in)) {
                key.text = "\n";
                pasted_return = true;
                return true;
            }
            return is(Key::Enter);
        }
        switch (event.wVirtualKeyCode) {
            case VK_BACK: return is(key.ctrl ? Key::DeleteWord : Key::Backspace);
            case VK_DELETE: return is(Key::Delete);
            case VK_LEFT: return is(Key::Left);
            case VK_RIGHT: return is(Key::Right);
            case VK_UP: return is(Key::Up);
            case VK_DOWN: return is(Key::Down);
            case VK_HOME: return is(Key::Home);
            case VK_END: return is(Key::End);
        }
        switch (c) {
            case 1: return is(Key::Home);
            case 3: return is(Key::Interrupt);
            case 4: case 26: return is(Key::Eof);
            case 5: return is(Key::End);
            case 12: return is(Key::ClearScreen);
            case 21: return is(Key::ClearLine);
            case 23: return is(Key::DeleteWord);
            case L'\n':
                if (after_return) continue;  // the rest of a pasted line break
                return is(Key::LineFeed);
        }
        if (c == L'\t') {
            key.text = "\t";
            return true;
        }
        if (c < 32 || c == 127) continue;
        if (c >= 0xD800 && c < 0xDC00) {
            first_half = c;
            continue;
        }
        std::wstring wide(1, c);
        if (c >= 0xDC00 && c < 0xE000 && first_half != 0) wide.insert(wide.begin(), first_half);
        for (int i = 0; i < (event.wRepeatCount > 1 ? event.wRepeatCount : 1); ++i) key.text += to_utf8(wide);
        return true;
    }
    return false;
}

// let the user write a message at the prompt; false when they want to leave
bool edit_message(Editor & editor, const std::string & prompt, HANDLE out) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    // key events, including Ctrl+C as a key
    DWORD editing = g_in_mode & ~(ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT |
                                  ENABLE_VIRTUAL_TERMINAL_INPUT);
    SetConsoleMode(in, editing);
    int rows = 24, cols = 80;
    terminal_size(rows, cols);
    editor.resize(rows, cols);
    write_all(out, editor.start(prompt));
    Editor::Result result = Editor::Result::Editing;
    for (Key key; result == Editor::Result::Editing && read_key(in, key);) {
        if (terminal_size(rows, cols)) editor.resize(rows, cols);
        std::string screen;
        result = editor.press(key, screen);
        write_all(out, screen);
    }
    SetConsoleMode(in, editing | ENABLE_PROCESSED_INPUT);  // Ctrl+C stops the answer again
    return result == Editor::Result::Submit;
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
    bool multiline = has_multiline_flag(launch.command);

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
            SetConsoleMode(in, (g_in_mode | ENABLE_PROCESSED_INPUT) & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT));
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
        Editor editor(launch.config.ctrl_enter);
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
                    std::string prompt = filter.prompt();
                    filter.input_sent();
                    bool send = edit_message(editor, prompt, out);
                    write_all(keys, encode_for_llama(send ? editor.message() : "/exit", multiline));
                    if (!send) {
                        CloseHandle(keys);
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
