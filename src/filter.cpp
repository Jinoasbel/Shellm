#include "filter.hpp"
#include "render.hpp"

#include <algorithm>

namespace {

bool blank(std::string_view s) { return s.find_first_not_of(" \t\r\n") == std::string_view::npos; }

// Offset up to which the markdown is made of finished blocks (0 if none).
size_t commit_point(const std::string & s) {
    size_t cut = 0, fence_len = 0, fence_indent = 0;
    char fence = 0;
    const char * math = nullptr;  // closer of an open block of display maths
    bool content = false, blank_seen = false;
    for (size_t pos = 0; pos < s.size();) {
        size_t eol = s.find('\n', pos);
        bool complete = eol != std::string::npos;
        std::string_view line(s.data() + pos, (complete ? eol : s.size()) - pos);
        size_t indent = std::min(line.find_first_not_of(' '), line.size());
        std::string_view t = line.substr(indent);
        size_t run = 0;
        if (!t.empty() && (t[0] == '`' || t[0] == '~'))
            run = std::min(t.find_first_not_of(t[0]), t.size());

        if (fence) {
            if (complete && run >= fence_len && t[0] == fence && blank(t.substr(run))) {
                fence = 0;
                if (fence_indent == 0) cut = eol + 1;
            }
        } else if (math) {
            if (line.find(math) != std::string_view::npos) math = nullptr;
        } else if (blank(t)) {
            blank_seen = content;
        } else {
            bool opens = run >= 3 && (t[0] == '~' || t.find('`', run) == std::string_view::npos);
            // indented lines may continue a list item, so never split before one
            if (indent == 0 && (blank_seen || (opens && content))) cut = pos;
            blank_seen = false;
            content = true;
            auto unclosed = [&](const char * open, const char * close) {
                if (t.find(open) == 0 && t.find(close, 2) == std::string_view::npos) math = close;
            };
            unclosed("$$", "$$");
            unclosed("\\[", "\\]");
            unclosed("\\begin{", "\\end{");
            if (opens) {
                fence = t[0];
                fence_len = run;
                fence_indent = indent;
            }
        }
        if (!complete) break;
        pos = eol + 1;
    }
    return cut;
}

// number of bytes at the end of s that are the start of an unfinished character
size_t partial_utf8(std::string_view s) {
    for (size_t back = 1; back <= 3 && back <= s.size(); ++back) {
        unsigned char c = s[s.size() - back];
        if ((c & 0xc0) == 0x80) continue;
        size_t need = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        return need > back ? back : 0;
    }
    return 0;
}

}  // namespace

std::string Filter::feed(std::string_view bytes) {
    std::string data = pending_ + std::string(bytes);
    pending_.clear();
    size_t keep = partial_utf8(data);
    std::string tail = data.substr(data.size() - keep);
    data.resize(data.size() - keep);

    for (size_t i = 0; i < data.size();) {
        if (data[i] != '\x1b') {
            size_t j = std::min(data.find('\x1b', i), data.size());
            text(std::string_view(data).substr(i, j - i));
            i = j;
            continue;
        }
        size_t end = i + 1;  // one past the sequence
        bool done = false;
        if (end < data.size() && data[end] == '[') {
            for (++end; end < data.size() && !done; ++end) done = data[end] >= 0x40 && data[end] <= 0x7e;
        } else if (end < data.size()) {
            ++end;
            done = true;
        }
        if (!done) {
            pending_ = data.substr(i);
            break;
        }
        escape(std::string_view(data).substr(i, end - i));
        i = end;
    }
    pending_ += tail;
    return tick();
}

std::string Filter::tick() {
    if (armed_ && !colored_) update();
    spin();
    return take();
}

std::string Filter::finish() {
    release_held();
    end_segment();
    if (hidden_) out_ += "\r\x1b[K";
    hidden_ = false;
    out_ += pending_;
    pending_.clear();
    return take();
}

std::string Filter::take() {
    std::string out;
    out.swap(out_);
    return out;
}

void Filter::spin() {
    auto now = Clock::now();
    if (!hidden_ || now - spun_ < std::chrono::milliseconds(100)) return;
    spun_ = now;
    out_ += std::string("\r\x1b[2mthinking ") + "|/-\\"[frame_++ % 4] + "\x1b[0m";
}

void Filter::text(std::string_view s) {
    if (hidden_) return;
    if (holding_) {
        held_ += s;
    } else if (armed_ && !colored_) {
        for (char c : s) {
            if (c == '\r' || (trim_ && c == '\n')) continue;
            md_ += c;
            trim_ = false;
        }
    } else {
        if (grey_ && !config_.theme.emoji) out_ += without_emoji(s, false);
        else out_ += s;
        at_line_start_ = s.back() == '\n' || s.back() == '\r';
        size_t newline = s.find_last_of("\r\n");
        if (newline != std::string_view::npos) line_.clear();
        line_ += s.substr(newline == std::string_view::npos ? 0 : newline + 1);
        if (line_.size() > 200) line_.erase(0, line_.size() - 200);
    }
}

void Filter::release_held() {
    if (!holding_) return;
    holding_ = false;
    if (held_.find("[ Prompt:") == std::string::npos) out_ += held_;
    held_.clear();
}

void Filter::escape(std::string_view seq) {
    if (seq.size() >= 3 && seq[1] == '[' && seq.back() == 'm') {
        std::string_view p = seq.substr(2, seq.size() - 3);
        release_held();
        grey_ = p == "90";
        // llama-cli prints reasoning in grey (90)
        if (grey_ && !config_.show_thinking) {
            if (!hidden_) {
                end_segment();
                fresh_line();
                colored_ = hidden_ = true;
                spun_ = {};
                at_line_start_ = false;
            }
            return;
        }
        if (hidden_) {  // any other colour ends it
            hidden_ = false;
            out_ += "\r\x1b[K";
            at_line_start_ = true;
            trim_ = true;
        }
        if (p.empty() || p == "0") {
            colored_ = false;
            if (in_input_ && external_echo_) at_line_start_ = true;
            in_input_ = false;
        } else {
            if (!colored_) end_segment();
            colored_ = true;
            // 32: user input (llama-cli), 33: echoed prompt (llama-completion)
            if (p == "32" || p == "33") armed_ = true;
            if (p == "32") in_input_ = true;
            if (p == "35" && !config_.show_metrics) {  // timings come in magenta
                holding_ = true;
                held_ = seq;
                return;
            }
        }
    }
    out_ += seq;
}

void Filter::erase_preview() {
    if (shown_.empty()) return;
    out_ += "\r";
    if (shown_.size() > 1) out_ += "\x1b[" + std::to_string(shown_.size() - 1) + "A";
    out_ += "\x1b[J";
    shown_.clear();
    at_line_start_ = true;
}

void Filter::fresh_line() {
    if (!at_line_start_) out_ += "\r\n";
    at_line_start_ = true;
}

void Filter::emit_block(const std::string & markdown) {
    auto lines = render_markdown(markdown, cols_ - 1, config_.theme);
    if (lines.empty()) return;
    fresh_line();
    if (wrote_block_) out_ += "\r\n";
    else for (size_t i = 0; i < markdown.size() && markdown[i] == '\n'; ++i) out_ += "\r\n";
    for (auto & l : lines) out_ += l + "\r\n";
    wrote_block_ = true;
    line_.clear();
}

// Rewrite the preview only from the first line that changed.
void Filter::redraw(const std::vector<std::string> & lines) {
    if (lines.empty()) return erase_preview();
    size_t same = 0;
    while (same < shown_.size() && same < lines.size() && shown_[same] == lines[same]) ++same;
    if (same == lines.size() && same == shown_.size()) return;
    if (same == lines.size()) --same;

    if (shown_.empty()) {
        fresh_line();
    } else if (same == shown_.size()) {
        out_ += "\r\n";  // only new lines below
    } else {             // the cursor is at the end of the last line shown
        size_t up = shown_.size() - 1 - same;
        out_ += "\r";
        if (up > 0) out_ += "\x1b[" + std::to_string(up) + "A";
        out_ += "\x1b[J";
    }
    for (size_t i = same; i < lines.size(); ++i) {
        if (i > same) out_ += "\r\n";
        out_ += lines[i];
    }
    shown_ = lines;
    at_line_start_ = false;
}

void Filter::update() {
    if (blank(md_)) {
        stale_ = false;
        return;
    }
    // rendering and drawing every token is wasted work: 25 frames a second look the same
    auto now = Clock::now();
    stale_ = now - previewed_ < std::chrono::milliseconds(40);
    if (stale_) return;
    previewed_ = now;

    size_t before = out_.size();
    out_ += "\x1b[?2026h";  // synchronised update: no flicker where supported
    size_t cut = commit_point(md_);
    if (cut > 0) {
        erase_preview();
        emit_block(md_.substr(0, cut));
        md_.erase(0, cut);
    }

    std::vector<std::string> lines;
    if (!blank(md_)) {
        lines = render_markdown(md_, cols_ - 1, config_.theme);
        if (wrote_block_ && !lines.empty()) lines.insert(lines.begin(), "");
        // only what fits on screen can be redrawn later, so preview the tail
        size_t room = static_cast<size_t>(std::max(rows_ - 1, 1));
        if (lines.size() > room) lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(room));
    }
    size_t opened = out_.size();
    redraw(lines);
    if (cut == 0 && out_.size() == opened) out_.resize(before);  // nothing changed
    else out_ += "\x1b[?2026l";
}
void Filter::end_segment() {
    erase_preview();
    stale_ = false;
    if (!md_.empty()) {
        // llama-completion prints its "> " prompt before changing colour
        std::string prompt;
        if (md_ == "> " || (md_.size() >= 3 && md_.compare(md_.size() - 3, 3, "\n> ") == 0)) {
            prompt = "> ";
            md_.resize(md_.size() - 2);
        }
        if (blank(md_)) {
            for (char c : md_) out_ += c == '\n' ? "\r\n" : std::string(1, c);
            at_line_start_ = md_.empty() ? at_line_start_ : md_.back() == '\n';
        } else {
            emit_block(md_);
        }
        if (!prompt.empty()) {
            out_ += prompt;
            at_line_start_ = false;
            line_ = prompt;
        }
        md_.clear();
    }
    wrote_block_ = false;
}
