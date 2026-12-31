// Linux and macOS: llama-cli writes to /dev/tty, so it runs inside a pseudo-terminal.
#include "platform.hpp"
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

int run_pty(char ** cmd, bool show_thinking) {
    termios original = {};
    winsize ws = {};
    tcgetattr(STDIN_FILENO, &original);
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);

    int master = -1;
    pid_t pid = forkpty(&master, nullptr, &original, &ws);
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
    filter.set_show_thinking(show_thinking);
    filter.resize(ws.ws_row ? ws.ws_row : 24, ws.ws_col ? ws.ws_col : 80);

    std::string input;  // typed or pasted text the child has not accepted yet
    bool stdin_open = true;
    bool typed_line = false;
    std::string line;           // what has been typed since the last Enter
    bool line_unsure = false;   // arrows or control keys were used
    bool clear_pending = false;
    char buf[8192];
    while (!g_killed) {
        if (g_resized) {
            g_resized = 0;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
                ioctl(master, TIOCSWINSZ, &ws);
                filter.resize(ws.ws_row, ws.ws_col);
            }
        }
        pollfd fds[2] = {
            {stdin_open && input.size() < 65536 ? STDIN_FILENO : -1, POLLIN, 0},
            {master, static_cast<short>(input.empty() ? POLLIN : POLLIN | POLLOUT), 0},
        };
        int ready = poll(fds, 2, clear_pending || filter.thinking() ? 100 : -1);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (ready == 0 && !clear_pending) {  // nothing new: keep the spinner turning
            write_all(STDOUT_FILENO, filter.tick());
            continue;
        }
        if (ready == 0) {  // llama-cli has erased "/cls": clear and redraw
            write_all(STDOUT_FILENO, "\x1b[H\x1b[2J\x1b[3J> ");
            clear_pending = false;
            continue;
        }
        if (fds[0].revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
            if (n > 0) {
                for (ssize_t k = 0; k < n; ++k) {
                    unsigned char key = static_cast<unsigned char>(buf[k]);
                    if (key == '\r') {
                        if (!line_unsure && line == "/cls" && filter.reading_input()) {
                            input.append(4, '\x7f');  // erase it instead of sending it to the model
                            clear_pending = true;
                        } else {
                            input += '\r';
                        }
                        line.clear();
                        line_unsure = false;
                        continue;
                    }
                    if (key == 0x7f || key == 0x08) {
                        if (!line.empty()) line.pop_back();
                    } else if (key < 0x20) {
                        line_unsure = true;
                    } else {
                        line += static_cast<char>(key);
                    }
                    input += static_cast<char>(key);
                }
                typed_line |= std::memchr(buf, '\r', static_cast<size_t>(n)) != nullptr;
            } else {
                stdin_open = false;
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

    write_all(STDOUT_FILENO, filter.finish() + "\x1b[0m");
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original);
    if (g_killed) kill(pid, SIGTERM);
    close(master);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (code == 0 && typed_line && !filter.saw_prompt()) {
        std::fputs("shellm: nothing was rendered because no coloured prompt was seen.\n"
                   "           Older llama.cpp builds need --color.\n", stderr);
    }
    return code;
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
    std::vector<char *> cmd;
    for (auto & arg : launch.command) cmd.push_back(const_cast<char *>(arg.c_str()));
    cmd.push_back(nullptr);
    // piped or redirected: stay out of the way
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        execvp(cmd[0], cmd.data());
        std::fprintf(stderr, "shellm: cannot run %s: %s\n", cmd[0], std::strerror(errno));
        return 127;
    }
    return run_pty(cmd.data(), launch.show_thinking);
}

}  // namespace platform
