// Linux and macOS: llama-cli runs inside a pseudo-terminal. shellm edits the message at the
// prompt itself and hands it over whole, so llama-cli only reads plain lines.
#include "platform.hpp"
#include "editor.hpp"
#include "filter.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#elif defined(__FreeBSD__)
#include <libutil.h>
#else
#include <pty.h>
#endif

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace platform {
namespace {

volatile sig_atomic_t g_resized = 0;
volatile sig_atomic_t g_killed = 0;

void on_winch(int) { g_resized = 1; }
void on_kill(int sig) { g_killed = sig; }

void write_all(int fd, const std::string & s) {
    for (size_t off = 0; off < s.size();) {
        ssize_t n = write(fd, s.data() + off, s.size() - off);
        if (n > 0) off += static_cast<size_t>(n);
        else if (errno != EINTR && errno != EAGAIN) return;
    }
}

// Turns terminal bytes into keys, including the extended codes for Shift+Enter and Ctrl+Enter.
class KeyReader {
public:
    void feed(const char * data, size_t size, std::deque<Key> & keys) {
        pending_.append(data, size);
        size_t i = 0;
        while (i < pending_.size()) {
            size_t used = pasting_ ? paste(i, keys) : one(i, keys);
            if (used == 0) break;  // the rest has not arrived yet
            i += used;
        }
        pending_.erase(0, i);
    }

private:
    std::string pending_;
    bool pasting_ = false;

    static void add(std::deque<Key> & keys, Key::Kind kind, int modifiers = 0, std::string text = "") {
        Key key;
        key.kind = kind;
        key.text = std::move(text);
        key.shift = modifiers & 1;
        key.alt = modifiers & 2;
        key.ctrl = modifiers & 4;
        keys.push_back(std::move(key));
    }

    static void control(std::deque<Key> & keys, int c) {  // Ctrl+A is 1, and so on
        switch (c) {
            case 1: add(keys, Key::Home); break;
            case 3: add(keys, Key::Interrupt); break;
            case 4: add(keys, Key::Eof); break;
            case 5: add(keys, Key::End); break;
            case 8: add(keys, Key::Backspace); break;
            case 9: add(keys, Key::Text, 0, "\t"); break;
            case 10: add(keys, Key::LineFeed); break;
            case 12: add(keys, Key::ClearScreen); break;
            case 13: add(keys, Key::Enter); break;
            case 21: add(keys, Key::ClearLine); break;
            case 23: add(keys, Key::DeleteWord); break;
        }
    }

    // a key reported with its code and modifiers (kitty protocol, xterm modifyOtherKeys)
    static void special(std::deque<Key> & keys, int code, int modifiers) {
        if (code == 13 || code == 57414) add(keys, Key::Enter, modifiers);  // 57414: keypad Enter
        else if (code == 127 || code == 8) add(keys, modifiers & 6 ? Key::DeleteWord : Key::Backspace);
        else if (code == 9) add(keys, Key::Text, 0, "\t");
        else if ((modifiers & 4) && code >= 'a' && code <= 'z') control(keys, code - 'a' + 1);
        else if (!(modifiers & 6) && code >= 32 && code < 127) add(keys, Key::Text, 0, std::string(1, static_cast<char>(code)));
    }

    size_t paste(size_t i, std::deque<Key> & keys) {  // bracketed paste: text is taken as it is
        size_t end = pending_.find("\x1b[201~", i);
        if (end != std::string::npos) {
            add(keys, Key::Text, 0, pending_.substr(i, end - i));
            pasting_ = false;
            return end + 6 - i;
        }
        size_t safe = pending_.size() > i + 5 ? pending_.size() - 5 : i;  // the end mark may be split
        while (safe > i && ((pending_[safe] & 0xc0) == 0x80 || pending_[safe - 1] == '\r')) --safe;
        if (safe > i) add(keys, Key::Text, 0, pending_.substr(i, safe - i));
        return safe - i;
    }

    size_t one(size_t i, std::deque<Key> & keys) {
        unsigned char c = pending_[i];
        size_t left = pending_.size() - i;
        if (c == 0x1b) {
            if (left < 2) return 0;
            char next = pending_[i + 1];
            if (next == '\r') { add(keys, Key::Enter, 2); return 2; }  // Alt+Enter
            if (next == 0x7f) { add(keys, Key::DeleteWord); return 2; }
            if (next != '[' && next != 'O') return 1;  // a lone Escape
            size_t end = i + 2;
            while (end < pending_.size() && !(pending_[end] >= 0x40 && pending_[end] <= 0x7e)) ++end;
            if (end == pending_.size()) return 0;
            sequence(pending_.substr(i + 2, end - i - 2), pending_[end], keys);
            return end + 1 - i;
        }
        if (c == 0x7f) { add(keys, Key::Backspace); return 1; }
        if (c < 32) { control(keys, c); return 1; }
        size_t end = i;
        while (end < pending_.size() && static_cast<unsigned char>(pending_[end]) >= 32 && pending_[end] != 0x7f) ++end;
        for (size_t back = 1; back <= 3 && back <= end - i; ++back) {  // keep half a character for later
            unsigned char b = pending_[end - back];
            if ((b & 0xc0) == 0x80) continue;
            size_t need = b >= 0xf0 ? 4 : b >= 0xe0 ? 3 : b >= 0xc0 ? 2 : 1;
            if (need > back && end == pending_.size()) end -= back;
            break;
        }
        if (end == i) return 0;
        add(keys, Key::Text, 0, pending_.substr(i, end - i));
        return end - i;
    }

    void sequence(const std::string & body, char final, std::deque<Key> & keys) {
        int value[3] = {0, 1, 0};
        size_t at = 0;
        for (int n = 0; n < 3 && at < body.size(); ++n) {
            if (body[at] >= '0' && body[at] <= '9') value[n] = std::atoi(body.c_str() + at);
            at = body.find(';', at);
            if (at == std::string::npos) break;
            ++at;
        }
        int modifiers = value[1] > 0 ? value[1] - 1 : 0;
        switch (final) {
            case 'u': special(keys, value[0], modifiers); break;
            case 'A': add(keys, Key::Up); break;
            case 'B': add(keys, Key::Down); break;
            case 'C': add(keys, Key::Right); break;
            case 'D': add(keys, Key::Left); break;
            case 'H': add(keys, Key::Home); break;
            case 'F': add(keys, Key::End); break;
            case '~':
                if (value[0] == 27) special(keys, value[2], modifiers);
                else if (value[0] == 1 || value[0] == 7) add(keys, Key::Home);
                else if (value[0] == 4 || value[0] == 8) add(keys, Key::End);
                else if (value[0] == 3) add(keys, Key::Delete);
                else if (value[0] == 200) pasting_ = true;
                break;
        }
    }
};

// ask for bracketed paste and for modifiers on Enter; terminals ignore what they do not know
const char * const KEYS_ON = "\x1b[?2004h\x1b[>1u\x1b[>4;2m\x1b[0m";
const char * const KEYS_OFF = "\x1b[>4;0m\x1b[<u\x1b[?2004l";

int run_pty(char ** cmd, const Config & config, bool chat, bool multiline) {
    termios original = {};
    winsize ws = {};
    tcgetattr(STDIN_FILENO, &original);
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);

    termios child = original;
    if (chat) {  // llama-cli gets whole lines of any length from us: no echo, no line editing
        child.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON);
        child.c_cc[VMIN] = 1;
        child.c_cc[VTIME] = 0;
    }

    int master = -1;
    pid_t pid = forkpty(&master, nullptr, &child, &ws);
    if (pid < 0) {
        std::perror("shellm: forkpty");
        return 1;
    }
    if (pid == 0) {
        // llama-cli must use colours: they mark where answers start and end
        unsetenv("NO_COLOR");
        const char * term = getenv("TERM");
        if (!term || std::strcmp(term, "dumb") == 0) setenv("TERM", "xterm-256color", 1);
        execvp(cmd[0], cmd);
        std::fprintf(stderr, "shellm: cannot run %s: %s\n", cmd[0], std::strerror(errno));
        _exit(127);
    }

    struct sigaction sa = {};
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_winch;
    sigaction(SIGWINCH, &sa, nullptr);
    sa.sa_handler = on_kill;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);

    // raw mode: every key, including Ctrl+C, goes to the child's terminal
    termios raw = original;
    cfmakeraw(&raw);
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);

    Filter filter;
    filter.configure(config);
    filter.resize(ws.ws_row ? ws.ws_row : 24, ws.ws_col ? ws.ws_col : 80);

    std::string input;  // typed or pasted text the child has not accepted yet
    bool stdin_open = true;
    Editor editor(config.ctrl_enter);
    KeyReader reader;
    std::deque<Key> keys;  // typed and not yet used: type-ahead waits here for the prompt
    bool editing = false;
    editor.resize(ws.ws_row ? ws.ws_row : 24, ws.ws_col ? ws.ws_col : 80);
    if (chat) filter.set_external_echo();
    auto use_keys = [&]() {  // hand waiting keys to the editor
        while (editing && !keys.empty()) {
            std::string screen;
            Editor::Result result = editor.press(keys.front(), screen);
            keys.pop_front();
            write_all(STDOUT_FILENO, screen);
            if (result == Editor::Result::Editing) continue;
            editing = false;
            write_all(STDOUT_FILENO, KEYS_OFF);
            input += encode_for_llama(result == Editor::Result::Submit ? editor.message() : "/exit", multiline);
        }
    };
    char buf[8192];
    while (!g_killed) {
        if (g_resized) {
            g_resized = 0;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
                ioctl(master, TIOCSWINSZ, &ws);
                filter.resize(ws.ws_row, ws.ws_col);
                editor.resize(ws.ws_row, ws.ws_col);
                if (editing) write_all(STDOUT_FILENO, editor.redraw());
            }
        }
        pollfd fds[2] = {
            {stdin_open && input.size() < 65536 ? STDIN_FILENO : -1, POLLIN, 0},
            {master, static_cast<short>(input.empty() ? POLLIN : POLLIN | POLLOUT), 0},
        };
        // once llama-cli shows its prompt and stays quiet, the editor takes over
        bool prompting = chat && !editing && filter.at_prompt() && input.empty();
        int ready = poll(fds, 2, prompting ? 30 : filter.waiting() ? 20 : -1);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (ready == 0 && prompting) {
            std::string prompt = filter.prompt();
            filter.input_sent();
            editing = true;
            write_all(STDOUT_FILENO, KEYS_ON);
            write_all(STDOUT_FILENO, editor.start(prompt));
            use_keys();
            continue;
        }
        if (ready == 0) {  // quiet: draw what is still due
            write_all(STDOUT_FILENO, filter.tick());
            continue;
        }
        if (fds[0].revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
            if (n <= 0) {
                stdin_open = false;
            } else if (!chat) {
                input.append(buf, static_cast<size_t>(n));
            } else {
                reader.feed(buf, static_cast<size_t>(n), keys);
                use_keys();
                if (!editing)  // llama-cli is busy: Ctrl+C must reach it now
                    for (size_t k = keys.size(); k-- > 0;)
                        if (keys[k].kind == Key::Interrupt) {
                            input += '\x03';
                            keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(k));
                        }
            }
        }
        if (fds[1].revents & POLLOUT) {
            ssize_t n = write(master, input.data(), input.size());
            if (n > 0) input.erase(0, static_cast<size_t>(n));
        }
        if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t n = read(master, buf, sizeof buf);
            if (n > 0) write_all(STDOUT_FILENO, filter.feed({buf, static_cast<size_t>(n)}));
            else if (n == 0 || (errno != EAGAIN && errno != EINTR)) break;  // child is gone
        }
    }

    if (editing) write_all(STDOUT_FILENO, KEYS_OFF);
    write_all(STDOUT_FILENO, filter.finish() + "\x1b[0m");
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original);
    if (g_killed) kill(pid, SIGTERM);
    close(master);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

}  // namespace

void setup() {}
void restore() {}

std::vector<std::string> arguments(int argc, char ** argv) { return {argv, argv + argc}; }

std::filesystem::path config_file() {
    if (const char * file = std::getenv("SHELLM_CONFIG")) return file;
    const char * xdg = std::getenv("XDG_CONFIG_HOME");
    const char * home = std::getenv("HOME");
    std::filesystem::path base = xdg && *xdg ? std::filesystem::path(xdg)
                                             : std::filesystem::path(home ? home : ".") / ".config";
    return base / "shellm" / "config.bin";
}

bool terminal_size(int & rows, int & cols) {
    winsize ws = {};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0) return false;
    rows = ws.ws_row;
    cols = ws.ws_col;
    return true;
}

int run(const Launch & launch) {
    std::vector<std::string> command = launch.command;
    bool interactive = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
    bool chat = interactive && is_llama_chat(command.front());
    // colours mark where answers start; simple input reads the lines we send as they are
    if (chat) command.insert(command.end(), {"--color", "on", "--simple-io"});

    std::vector<char *> cmd;
    for (auto & arg : command) cmd.push_back(const_cast<char *>(arg.c_str()));
    cmd.push_back(nullptr);
    if (!interactive) {  // piped or redirected: stay out of the way
        execvp(cmd[0], cmd.data());
        std::fprintf(stderr, "shellm: cannot run %s: %s\n", cmd[0], std::strerror(errno));
        return 127;
    }
    return run_pty(cmd.data(), launch.config, chat, has_multiline_flag(launch.command));
}

}  // namespace platform
