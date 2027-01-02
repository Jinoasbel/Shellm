#include "editor.hpp"
#include "render.hpp"

#include <algorithm>

namespace {
const char * const GREEN = "\x1b[1;32m";  // llama-cli's colour for what you type
}

std::string Editor::start(const std::string & prompt) {
    prompt_ = prompt;
    buffer_.clear();
    cursor_ = top_ = below_ = 0;
    browsing_ = history_.size();
    return redraw();
}

std::string Editor::redraw() {
    std::string out;
    draw(out, false);
    return out;
}

size_t Editor::line_start(size_t at) const {
    size_t found = at == 0 ? std::string::npos : buffer_.rfind('\n', at - 1);
    return found == std::string::npos ? 0 : found + 1;
}

size_t Editor::line_end(size_t at) const {
    size_t found = buffer_.find('\n', at);
    return found == std::string::npos ? buffer_.size() : found;
}

// the start of the character before `at` (an emoji made of several code points is one)
size_t Editor::previous(size_t at) const {
    if (at == 0) return 0;
    if (buffer_[at - 1] == '\n') return at - 1;
    size_t last = line_start(at);
    for (size_t i = last; i < at;) {
        int width;
        last = i;
        i += next_character(buffer_, i, width);
    }
    return last;
}

int Editor::margin(size_t row) const { return row == 0 ? display_width(prompt_) : 2; }

std::vector<Editor::Row> Editor::layout() const {
    std::vector<Row> rows;
    size_t start = 0;
    int used = 0;
    for (size_t i = 0; i < buffer_.size();) {
        if (buffer_[i] == '\n') {
            rows.push_back({start, i});
            start = ++i;
            used = 0;
            continue;
        }
        int width;
        size_t n = next_character(buffer_, i, width);
        if (used > 0 && used + width > std::max(cols_ - 1 - margin(rows.size()), 4)) {
            rows.push_back({start, i});
            start = i;
            used = 0;
        }
        used += width;
        i += n;
    }
    rows.push_back({start, buffer_.size()});
    return rows;
}

size_t Editor::row_of(const std::vector<Row> & rows) const {
    size_t row = 0;
    while (row + 1 < rows.size() && rows[row + 1].start <= cursor_) ++row;
    return row;
}

// Redraw the input from its first drawn row. While editing, only what fits on screen is drawn,
// because rows that have scrolled away cannot be changed.
void Editor::draw(std::string & out, bool everything) {
    std::vector<Row> rows = layout();
    size_t row = row_of(rows);
    size_t height = static_cast<size_t>(std::max(rows_ - 1, 1));
    size_t first = 0, last = rows.size();
    if (!everything) {
        if (row < top_) top_ = row;
        if (row >= top_ + height) top_ = row + 1 - height;
        if (top_ + height > rows.size()) top_ = rows.size() > height ? rows.size() - height : 0;
        first = top_;
        last = std::min(rows.size(), top_ + height);
    }
    out += "\x1b[?2026h";
    if (below_ > 0) out += "\x1b[" + std::to_string(below_) + "A";
    out += "\r\x1b[J";
    out += GREEN;
    for (size_t i = first; i < last; ++i) {
        if (i > first) out += "\r\n";
        out += i == 0 ? prompt_ : "  ";
        out.append(buffer_, rows[i].start, rows[i].end - rows[i].start);
    }
    if (!everything) {  // put the cursor back where it belongs
        if (last - 1 > row) out += "\x1b[" + std::to_string(last - 1 - row) + "A";
        int column = margin(row) + display_width(std::string_view(buffer_).substr(rows[row].start, cursor_ - rows[row].start));
        out += "\x1b[" + std::to_string(column + 1) + "G";
        below_ = row - first;
    }
    out += "\x1b[?2026l";
}

void Editor::insert(const std::string & text) {
    std::string clean;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\r' || c == '\n') {
            clean += '\n';
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else if (c == '\t') {
            clean += "    ";
        } else if (static_cast<unsigned char>(c) >= 32 && c != 127) {
            clean += c;
        }
    }
    buffer_.insert(cursor_, clean);
    cursor_ += clean.size();
}

void Editor::erase(size_t from, size_t to) {
    buffer_.erase(from, to - from);
    cursor_ = from;
}

// up or down a row; beyond the first or last row, walk through earlier messages
void Editor::vertical(int step) {
    std::vector<Row> rows = layout();
    size_t row = row_of(rows);
    if (step < 0 ? row == 0 : row + 1 == rows.size()) {
        if (step < 0 ? browsing_ == 0 : browsing_ >= history_.size()) return;
        if (browsing_ == history_.size()) draft_ = buffer_;
        browsing_ += static_cast<size_t>(step);
        buffer_ = browsing_ == history_.size() ? draft_ : history_[browsing_];
        cursor_ = buffer_.size();
        return;
    }
    std::string_view text(buffer_);
    int column = margin(row) + display_width(text.substr(rows[row].start, cursor_ - rows[row].start));
    const Row & target = rows[row + static_cast<size_t>(step)];
    int at = margin(row + static_cast<size_t>(step));
    for (cursor_ = target.start; cursor_ < target.end;) {
        int width;
        size_t n = next_character(buffer_, cursor_, width);
        if (at + width > column) break;
        at += width;
        cursor_ += n;
    }
}

Editor::Result Editor::submit(std::string & out) {
    if (buffer_ == "/cls") {
        out += "\x1b[H\x1b[2J\x1b[3J";
        below_ = 0;
        out += start(prompt_);
        return Result::Editing;
    }
    cursor_ = buffer_.size();
    draw(out, true);
    out += "\r\n";
    below_ = 0;
    if (!buffer_.empty() && (history_.empty() || history_.back() != buffer_)) history_.push_back(buffer_);
    return Result::Submit;
}

Editor::Result Editor::press(const Key & key, std::string & out) {
    switch (key.kind) {
        case Key::Text:
            insert(key.text);
            break;
        case Key::Enter:
            if (key.shift || key.alt) insert("\n");
            else if (key.ctrl) return submit(out);
            else if (ctrl_enter_) insert("\n");
            else if (!buffer_.empty() && buffer_.back() == '\\') {  // a trailing \ continues, as in llama-cli
                buffer_.back() = '\n';
                cursor_ = buffer_.size();
            } else return submit(out);
            break;
        case Key::LineFeed:  // Ctrl+J, and Ctrl+Enter in some terminals
            if (ctrl_enter_) return submit(out);
            insert("\n");
            break;
        case Key::Eof:  // Ctrl+D
            if (buffer_.empty()) {
                out += "\r\n";
                return Result::Exit;
            }
            if (ctrl_enter_) return submit(out);
            break;
        case Key::Interrupt:  // Ctrl+C: drop the input, or leave if there is none
            if (buffer_.empty()) {
                out += "\r\n";
                return Result::Exit;
            }
            erase(0, buffer_.size());
            break;
        case Key::Backspace:
            if (cursor_ > 0) erase(previous(cursor_), cursor_);
            break;
        case Key::Delete:
            if (cursor_ < buffer_.size()) {
                int width;
                erase(cursor_, cursor_ + next_character(buffer_, cursor_, width));
            }
            break;
        case Key::Left:
            cursor_ = previous(cursor_);
            break;
        case Key::Right:
            if (cursor_ < buffer_.size()) {
                int width;
                cursor_ += next_character(buffer_, cursor_, width);
            }
            break;
        case Key::Up: vertical(-1); break;
        case Key::Down: vertical(1); break;
        case Key::Home: cursor_ = line_start(cursor_); break;
        case Key::End: cursor_ = line_end(cursor_); break;
        case Key::ClearLine: erase(line_start(cursor_), cursor_); break;
        case Key::DeleteWord: {
            size_t from = cursor_;
            while (from > line_start(cursor_) && buffer_[from - 1] == ' ') --from;
            while (from > line_start(cursor_) && buffer_[from - 1] != ' ') --from;
            erase(from, cursor_);
            break;
        }
        case Key::ClearScreen:
            out += "\x1b[H\x1b[2J\x1b[3J";
            below_ = 0;
            break;
    }
    draw(out, false);
    return Result::Editing;
}

std::string encode_for_llama(const std::string & message, bool multiline_flag) {
    // llama-cli reads line by line: a trailing \ switches between "go on" and "send", and it
    // drops a trailing / . A space keeps those characters when they are part of the message.
    std::string out;
    for (size_t start = 0;;) {
        size_t end = message.find('\n', start);
        bool last = end == std::string::npos;
        std::string line = message.substr(start, last ? end : end - start);
        bool special = !line.empty() && (line.back() == '\\' || line.back() == '/');
        if (last != multiline_flag) {  // a line that needs no marker
            if (special) line += ' ';
        } else {
            line += '\\';
        }
        out += line + '\n';
        if (last) return out;
        start = end + 1;
    }
}
