#include "render.hpp"
#include "latex.hpp"
#include "width_table.hpp"

#include <md4c.h>

#include <algorithm>
#include <cstdlib>

namespace {

const std::string RESET = "\x1b[0m";

std::string dim(const std::string & s) { return "\x1b[2m" + s + RESET; }

std::string repeat(const std::string & s, int n) {
    std::string r;
    for (int i = 0; i < n; ++i) r += s;
    return r;
}

// length of the escape sequence starting at s[i] (only CSI is ever generated here)
size_t esc_len(std::string_view s, size_t i) {
    size_t j = i + 2;
    while (j < s.size() && !(s[j] >= 0x40 && s[j] <= 0x7e)) ++j;
    return std::min(j + 1, s.size()) - i;
}

// decode one UTF-8 character at s[i]; returns its byte length
size_t decode(std::string_view s, size_t i, char32_t & cp) {
    unsigned char c = s[i];
    size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (i + n > s.size()) n = 1;
    cp = static_cast<char32_t>(n == 1 ? c : c & (0x7f >> n));
    for (size_t k = 1; k < n; ++k) cp = (cp << 6) | static_cast<char32_t>(s[i + k] & 0x3f);
    return n;
}

template <size_t N>
bool listed(char32_t cp, const char32_t (&ranges)[N][2]) {
    auto * end = ranges + N;
    auto * it = std::lower_bound(ranges, end, cp, [](const char32_t (&r)[2], char32_t c) { return r[1] < c; });
    return it != end && cp >= (*it)[0];
}

int char_width(char32_t cp) {
    if (cp < 0x300) return 1;
    return listed(cp, ZERO_RANGES) ? 0 : listed(cp, WIDE_RANGES) ? 2 : 1;
}

// The next on-screen character at s[i]: its length in bytes and its width. Emoji built
// from several code points (scientist, red heart, flags, skin tones) count as one.
size_t cluster(std::string_view s, size_t i, int & width) {
    char32_t base;
    size_t len = decode(s, i, base);
    width = char_width(base);
    bool half_flag = base >= 0x1F1E6 && base <= 0x1F1FF;
    while (i + len < s.size()) {
        char32_t next;
        size_t n = decode(s, i + len, next);
        if (next < 0x80) break;
        if (next == 0x200D && base >= 0x2000 && i + len + n < s.size()) {  // joiner: the next one adds nothing
            char32_t joined;
            n += decode(s, i + len + n, joined);
        } else if (next == 0xFE0F) {  // "show as emoji" takes two columns
            width = 2;
        } else if (half_flag && next >= 0x1F1E6 && next <= 0x1F1FF) {
            width = 2;
            half_flag = false;
        } else if (!(width == 2 && next >= 0x1F3FB && next <= 0x1F3FF) && char_width(next) != 0) {
            break;
        }
        len += n;
    }
    return len;
}

// styles still switched on at the end of s
std::string active_style(std::string_view s) {
    std::string style;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\x1b') continue;
        std::string seq(s.substr(i, esc_len(s, i)));
        if (seq == RESET) style.clear(); else if (seq.back() == 'm') style += seq;
        i += seq.size() - 1;
    }
    return style;
}

// word wrap that ignores escape codes and carries styles across line breaks
std::vector<std::string> wrap(std::string_view s, int width) {
    std::vector<std::string> lines;
    std::string cur;
    int w = 0;
    size_t space = std::string::npos;  // last possible break point in cur
    bool word_seen = false;            // leading indentation is not a break point

    auto brk = [&](size_t end, size_t resume) {
        std::string head = cur.substr(0, end);
        std::string tail = resume < cur.size() ? cur.substr(resume) : "";
        std::string style = active_style(head);
        if (head.find('\x1b') != std::string::npos) head += RESET;
        lines.push_back(head);
        cur = style + tail;
        w = display_width(cur);
        space = std::string::npos;
        word_seen = w > 0;
    };

    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\x1b') {
            size_t n = esc_len(s, i);
            cur += s.substr(i, n);
            i += n;
            continue;
        }
        if (s[i] == '\n') { brk(cur.size(), cur.size()); ++i; continue; }
        int cw;
        size_t n = cluster(s, i, cw);
        if (w + cw > width && w > 0) {
            if (s[i] == ' ') { brk(cur.size(), cur.size()); i += n; continue; }
            if (space != std::string::npos) brk(space, space + 1);
            if (w + cw > width && w > 0) brk(cur.size(), cur.size());
        }
        if (s[i] == ' ') { if (word_seen) space = cur.size(); }
        else word_seen = true;
        cur += s.substr(i, n);
        w += cw;
        i += n;
    }
    if (w > 0) brk(cur.size(), cur.size());
    return lines;
}

std::string entity(std::string_view e) {
    if (e == "&amp;") return "&";
    if (e == "&lt;") return "<";
    if (e == "&gt;") return ">";
    if (e == "&quot;") return "\"";
    if (e == "&apos;") return "'";
    if (e == "&nbsp;") return " ";
    if (e.size() > 3 && e[1] == '#') {
        bool hex = e[2] == 'x' || e[2] == 'X';
        unsigned long cp = std::strtoul(std::string(e.substr(hex ? 3 : 2)).c_str(), nullptr, hex ? 16 : 10);
        if (cp >= 32 && cp < 127) return std::string(1, static_cast<char>(cp));
    }
    return std::string(e);
}

std::string colour_code(int rgb) {
    return "38;2;" + std::to_string(rgb >> 16) + ";" + std::to_string((rgb >> 8) & 255) + ";" + std::to_string(rgb & 255);
}

bool ends_in_gap(const std::string & s) {  // ignoring escape codes at the end
    size_t end = s.size();
    while (end > 0 && s[end - 1] == 'm') {
        size_t escape = s.rfind('\x1b', end - 1);
        if (escape == std::string::npos || s.find('m', escape) != end - 1) break;
        end = escape;
    }
    return end == 0 || s[end - 1] == ' ' || s[end - 1] == '\n';
}

struct Renderer {
    struct Prefix { std::string first, rest; bool used = false; };
    struct List { bool ordered; unsigned next; };

    int width;
    std::vector<std::string> out;
    std::string text;  // styled inline text of the block being built
    std::string code;
    bool in_code = false, in_table = false, gap = false;
    std::vector<std::string> styles;
    std::vector<Prefix> prefixes;
    std::vector<List> lists;
    std::vector<std::vector<std::string>> rows;
    std::vector<int> aligns;
    std::vector<std::pair<std::string, size_t>> links;  // url, start in text
    std::vector<MathSpan> math;
    const Theme * theme = nullptr;
    bool heading = false;

    // SGR parameters for an element: fixed attributes, then its chosen or built-in colour
    std::string style(Element e, std::string attributes, const char * fallback) const {
        std::string colour = theme->color[e] < 0 ? fallback : colour_code(theme->color[e]);
        if (!attributes.empty() && !colour.empty()) attributes += ';';
        return attributes + colour;
    }

    std::string paint(Element e, const char * fallback, const std::string & s) const {
        return "\x1b[" + style(e, "", fallback) + "m" + s + RESET;
    }

    std::string base() const {  // the paragraph colour, under every inline style
        return heading || theme->color[EL_P] < 0 ? "" : "\x1b[" + colour_code(theme->color[EL_P]) + "m";
    }

    void begin_text() {
        if (text.empty()) text = base();
    }

    void add_math(std::string & dest, const MathSpan & m, bool is_code) {
        if (is_code) {  // the dollar signs were part of some code after all
            dest += m.source;
        } else if (m.display && !in_table) {
            auto lines = latex_to_unicode(m.body, true);
            for (auto & l : lines)  // too wide to lay out: one line that can wrap
                if (display_width(l) > avail() - 4) { lines = latex_to_unicode(m.body, false); break; }
            if (!dest.empty() && dest.back() != '\n') dest += "\n";
            for (auto & l : lines) dest += "    " + l + "\n";
        } else {
            for (auto & l : latex_to_unicode(m.body, false)) dest += l;
        }
    }

    int avail() const {
        int w = width;
        for (auto & p : prefixes) w -= display_width(p.rest);
        return std::max(w, 8);
    }

    void emit(const std::string & line) {
        if (gap && !out.empty()) {
            std::string blank;
            for (auto & p : prefixes) if (p.used) blank += p.rest;
            out.push_back(blank);
        }
        gap = false;
        std::string full;
        for (auto & p : prefixes) {
            full += p.used ? p.rest : p.first;
            p.used = true;
        }
        out.push_back(full + line);
    }

    void flush() {
        if (in_table || text.empty()) return;
        for (auto & l : wrap(text, avail())) emit(l);
        text.clear();
    }

    void push_style(const std::string & sgr) {
        begin_text();
        styles.push_back(sgr.empty() ? "" : "\x1b[" + sgr + "m");
        text += styles.back();
    }

    void pop_style() {
        if (!styles.empty()) styles.pop_back();
        text += RESET + base();
        for (auto & s : styles) text += s;
    }

    void code_block() {
        std::string lang;
        std::swap(lang, text);  // enter_block parked the language name here
        emit(dim(lang.empty() ? "┌─" : "┌─ " + lang));
        if (!code.empty() && code.back() == '\n') code.pop_back();
        size_t start = 0;
        while (start <= code.size()) {
            size_t end = code.find('\n', start);
            if (end == std::string::npos) end = code.size();
            std::string line;
            for (char c : code.substr(start, end - start)) {
                if (c == '\t') line += "    ";
                else if (static_cast<unsigned char>(c) >= 32) line += c;
            }
            // no gutter in front of code, so that copying it stays clean
            auto parts = wrap("\x1b[" + style(EL_PRE, "", "33") + "m" + line, avail());
            if (parts.empty()) emit("");
            for (auto & p : parts) emit(p);
            start = end + 1;
        }
        emit(dim("└─"));
        code.clear();
    }

    void table() {
        size_t cols = 0;
        for (auto & r : rows) cols = std::max(cols, r.size());
        if (cols == 0) return;
        std::vector<int> w(cols, 1);
        for (auto & r : rows)
            for (size_t c = 0; c < r.size(); ++c) w[c] = std::max(w[c], display_width(r[c]));

        // shrink the widest column until the table fits
        int room = avail() - static_cast<int>(3 * cols + 1);
        int total = 0;
        for (int x : w) total += x;
        while (total > room) {
            auto widest = std::max_element(w.begin(), w.end());
            if (*widest <= 4) break;
            --*widest;
            --total;
        }

        std::vector<std::vector<std::vector<std::string>>> cells;
        for (auto & r : rows) {
            cells.emplace_back(cols);
            for (size_t c = 0; c < r.size(); ++c) {
                cells.back()[c] = wrap(r[c], w[c]);
            }
        }

        int margin = 0;
        for (auto & p : prefixes) margin += display_width(p.rest);
        total = 0;
        for (int x : w) total += x + 3;
        bool fits = total + 1 <= avail();

        auto rule = [&](const char * left, const char * mid, const char * right) {
            std::string s = left;
            for (size_t c = 0; c < cols; ++c) s += repeat("─", w[c] + 2) + (c + 1 < cols ? mid : right);
            emit(paint(EL_TABLE, "2", s));
        };
        rule("┌", "┬", "┐");
        for (size_t r = 0; r < cells.size(); ++r) {
            size_t height = 1;
            for (auto & cell : cells[r]) height = std::max(height, cell.size());
            for (size_t k = 0; k < height; ++k) {
                std::string line = paint(EL_TABLE, "2", "│");
                int border = margin + 1;  // screen column of the latest border
                for (size_t c = 0; c < cols; ++c) {
                    std::string s = k < cells[r][c].size() ? cells[r][c][k] : "";
                    int pad = std::max(0, w[c] - display_width(s));
                    int align = c < aligns.size() ? aligns[c] : 0;
                    int left = align == MD_ALIGN_RIGHT ? pad : align == MD_ALIGN_CENTER ? pad / 2 : 0;
                    if (r == 0) s = "\x1b[1m" + s + RESET;
                    line += " " + std::string(left, ' ') + s + std::string(pad - left, ' ') + " ";
                    // jump there, so that a terminal that draws an emoji wider or narrower cannot shift it
                    border += w[c] + 3;
                    if (fits) line += "\x1b[" + std::to_string(border) + "G";
                    line += paint(EL_TABLE, "2", "│");
                }
                emit(line);
            }
            if (r + 1 < cells.size()) rule("├", "┼", "┤");
        }
        rule("└", "┴", "┘");
    }
};

int enter_block(MD_BLOCKTYPE type, void * detail, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    switch (type) {
        case MD_BLOCK_QUOTE:
            r.flush();
            r.prefixes.push_back({r.paint(EL_QUOTE, "2", "│ "), r.paint(EL_QUOTE, "2", "│ ")});
            break;
        case MD_BLOCK_UL:
            r.flush();
            r.lists.push_back({false, 0});
            break;
        case MD_BLOCK_OL:
            r.flush();
            r.lists.push_back({true, static_cast<MD_BLOCK_OL_DETAIL *>(detail)->start});
            break;
        case MD_BLOCK_LI: {
            r.flush();
            auto * li = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
            auto & list = r.lists.back();
            std::string marker = list.ordered ? std::to_string(list.next++) + ". " : "• ";
            if (li->is_task) marker = li->task_mark == ' ' ? "☐ " : "☑ ";
            r.prefixes.push_back({r.paint(EL_LI, "36", marker), std::string(display_width(marker), ' ')});
            break;
        }
        case MD_BLOCK_HR:
            r.flush();
            r.emit(dim(repeat("─", r.avail())));
            break;
        case MD_BLOCK_H: {
            r.flush();
            unsigned level = static_cast<MD_BLOCK_H_DETAIL *>(detail)->level;
            r.heading = true;
            r.push_style(r.style(static_cast<Element>(EL_H1 + level - 1), level <= 2 ? "1;4" : "1", level == 1 ? "35" : "36"));
            break;
        }
        case MD_BLOCK_CODE: {
            r.flush();
            auto * cd = static_cast<MD_BLOCK_CODE_DETAIL *>(detail);
            r.in_code = true;
            r.text.assign(cd->lang.text ? cd->lang.text : "", cd->lang.size);
            break;
        }
        case MD_BLOCK_P:
            r.flush();
            break;
        case MD_BLOCK_TABLE:
            r.flush();
            r.in_table = true;
            r.rows.clear();
            r.aligns.clear();
            break;
        case MD_BLOCK_TR:
            r.rows.emplace_back();
            break;
        case MD_BLOCK_TH:
            r.aligns.push_back(static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align);
            r.text.clear();
            break;
        case MD_BLOCK_TD:
            r.text.clear();
            break;
        default:
            break;
    }
    return 0;
}

int leave_block(MD_BLOCKTYPE type, void *, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    bool top = r.lists.empty();  // lists are kept compact: no blank lines inside
    switch (type) {
        case MD_BLOCK_QUOTE:
            r.flush();
            r.prefixes.pop_back();
            r.gap = top;
            break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            r.lists.pop_back();
            r.gap = r.lists.empty();
            break;
        case MD_BLOCK_LI:
            r.flush();
            if (!r.prefixes.back().used) r.emit("");
            r.prefixes.pop_back();
            break;
        case MD_BLOCK_H:
            r.pop_style();
            r.flush();
            r.heading = false;
            r.gap = true;
            break;
        case MD_BLOCK_CODE:
            r.code_block();
            r.in_code = false;
            r.gap = top;
            break;
        case MD_BLOCK_P:
            r.flush();
            r.gap = top;
            break;
        case MD_BLOCK_HR:
            r.gap = true;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            r.rows.back().push_back(r.text);
            r.text.clear();
            break;
        case MD_BLOCK_TABLE:
            r.in_table = false;
            r.table();
            r.gap = top;
            break;
        default:
            break;
    }
    return 0;
}

int enter_span(MD_SPANTYPE type, void * detail, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    switch (type) {
        case MD_SPAN_EM: r.push_style(r.style(EL_I, "3", "")); break;
        case MD_SPAN_STRONG: r.push_style(r.style(EL_B, "1", "")); break;
        case MD_SPAN_DEL: r.push_style("9"); break;
        case MD_SPAN_CODE: r.push_style(r.style(EL_CODE, "", "36")); break;
        case MD_SPAN_A: {
            auto & href = static_cast<MD_SPAN_A_DETAIL *>(detail)->href;
            r.push_style(r.style(EL_A, "4", "34"));
            r.links.push_back({std::string(href.text, href.size), r.text.size()});
            break;
        }
        case MD_SPAN_IMG: r.begin_text(); r.text += "[image: "; break;
        default: break;
    }
    return 0;
}

int leave_span(MD_SPANTYPE type, void *, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    switch (type) {
        case MD_SPAN_EM:
        case MD_SPAN_STRONG:
        case MD_SPAN_DEL:
        case MD_SPAN_CODE:
            r.pop_style();
            break;
        case MD_SPAN_A: {
            auto link = r.links.back();
            r.links.pop_back();
            std::string shown = r.text.substr(link.second);
            r.pop_style();
            if (shown != link.first && "mailto:" + shown != link.first) {
                r.text += " " + dim("(" + link.first + ")") + r.base();
                for (auto & s : r.styles) r.text += s;
            }
            break;
        }
        case MD_SPAN_IMG: r.text += "]"; break;
        default: break;
    }
    return 0;
}

int on_text(MD_TEXTTYPE type, const MD_CHAR * s, MD_SIZE n, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    std::string_view v(s, n);
    if (type == MD_TEXT_BR || type == MD_TEXT_SOFTBR) {
        // chat models use single newlines as real line breaks
        if (r.in_table) r.text += " ";
        else if (display_width(r.text) > 0 && r.text.back() != '\n') r.text += "\n";
    } else if (type == MD_TEXT_ENTITY && !r.in_code) {
        r.begin_text();
        r.text += entity(v);
    } else {
        bool is_code = r.in_code || type == MD_TEXT_CODE;
        if (!r.in_code) r.begin_text();
        std::string plain;
        if (!r.theme->emoji && !is_code) {
            plain = without_emoji(v, ends_in_gap(r.text));
            v = plain;
        }
        std::string & dest = r.in_code ? r.code : r.text;
        for (size_t i = 0; i < v.size();) {
            char32_t cp;
            size_t len = decode(v, i, cp);
            if (cp >= MATH_MARK && cp - MATH_MARK < r.math.size())
                r.add_math(dest, r.math[cp - MATH_MARK], is_code);
            else if (r.in_code || static_cast<unsigned char>(v[i]) >= 32)
                dest += v.substr(i, len);
            i += len;
        }
    }
    return 0;
}

// md4c only sees a table whose header starts a new block, and takes every line after it as a
// row. Chat models often leave out those blank lines, so put them back.
std::string separate_tables(const std::string & md) {
    struct Line {
        std::string full, quote, body;  // body: without quote markers and indentation
    };
    std::vector<Line> lines;
    for (size_t pos = 0; pos < md.size();) {
        size_t end = std::min(md.find('\n', pos), md.size() - 1) + 1;
        Line line;
        line.full = md.substr(pos, end - pos);
        size_t start = 0;
        while (start < line.full.size() && std::string(" \t>").find(line.full[start]) != std::string::npos) ++start;
        size_t marker = line.full.substr(0, start).rfind('>');
        if (marker != std::string::npos) line.quote = line.full.substr(0, marker + 1);
        line.body = line.full.substr(start);
        while (!line.body.empty() && (line.body.back() == '\n' || line.body.back() == '\r')) line.body.pop_back();
        lines.push_back(line);
        pos = end;
    }
    auto delimiter = [](const std::string & s) {  // the |---|:---:| row under a header
        return s.find_first_not_of("|:- \t") == std::string::npos && s.find('|') != std::string::npos &&
               s.find('-') != std::string::npos;
    };

    std::string out, fence;
    bool in_table = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const Line & line = lines[i];
        bool marks_fence = line.body.compare(0, 3, "```") == 0 || line.body.compare(0, 3, "~~~") == 0;
        if (!fence.empty()) {  // code is left exactly as it is
            if (line.body.compare(0, 3, fence) == 0) fence.clear();
        } else if (in_table) {
            if (line.body.empty()) {
                in_table = false;
            } else if (marks_fence || line.body.find('|') == std::string::npos) {
                out += line.quote + "\n";
                in_table = false;
                if (marks_fence) fence = line.body.substr(0, 3);
            }
        } else if (marks_fence) {
            fence = line.body.substr(0, 3);
        } else if (i + 1 < lines.size() && line.body.find('|') != std::string::npos && delimiter(lines[i + 1].body)) {
            if (i > 0 && !lines[i - 1].body.empty()) out += line.quote + "\n";
            out += line.full + lines[++i].full;
            in_table = true;
            continue;
        }
        out += line.full;
    }
    return out;
}

}  // namespace

int display_width(std::string_view s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\x1b') { i += esc_len(s, i); continue; }
        int cw;
        i += cluster(s, i, cw);
        w += cw;
    }
    return w;
}

size_t next_character(std::string_view s, size_t at, int & width) { return cluster(s, at, width); }

std::string without_emoji(std::string_view s, bool at_gap) {
    static const struct { char32_t emoji; const char * plain; } PLAIN[] = {
        {0x2705, "✓"}, {0x2714, "✓"}, {0x2611, "✓"}, {0x274C, "✗"}, {0x274E, "✗"}, {0x2716, "✗"},
        {0x27A1, "→"}, {0x2B05, "←"}, {0x2B06, "↑"}, {0x2B07, "↓"}, {0x26A0, "!"},  {0x2757, "!"},
        {0x2753, "?"}, {0x2B50, "★"}, {0x1F31F, "★"}};
    std::string out;
    for (size_t i = 0; i < s.size();) {
        char32_t base;
        size_t first = decode(s, i, base);
        int width;
        size_t length = cluster(s, i, width);
        std::string_view whole = s.substr(i, length);
        bool symbol = (base >= 0x2300 && base <= 0x23FF) || (base >= 0x2600 && base <= 0x27BF) ||
                      (base >= 0x2B00 && base <= 0x2BFF);
        bool emoji = (base >= 0x1F000 && base <= 0x1FAFF) || (symbol && width == 2);
        if (whole.find("\u20E3") != std::string_view::npos) {
            out += whole.substr(0, first);  // keycap: keep the digit
        } else if (!emoji) {
            std::string kept(whole);
            size_t selector = kept.find("\uFE0F");
            if (selector != std::string::npos) kept.erase(selector, 3);
            out += kept;
        } else {
            const char * plain = nullptr;
            for (auto & p : PLAIN)
                if (p.emoji == base) plain = p.plain;
            bool gap = out.empty() ? at_gap : out.back() == ' ';
            if (plain) out += plain;
            else if (gap && i + length < s.size() && s[i + length] == ' ') ++length;  // no double spaces
        }
        i += length;
    }
    return out;
}

std::vector<std::string> render_markdown(std::string_view markdown, int width, const Theme & theme) {
    Renderer r;
    r.theme = &theme;
    r.width = std::max(width, 20);

    MD_PARSER parser = {};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML;  // NOHTML keeps <tags> visible
    parser.enter_block = enter_block;
    parser.leave_block = leave_block;
    parser.enter_span = enter_span;
    parser.leave_span = leave_span;
    parser.text = on_text;
    std::string source = separate_tables(extract_math(markdown, r.math));
    md_parse(source.data(), static_cast<MD_SIZE>(source.size()), &parser, &r);
    r.flush();

    // the streaming preview counts rows, so no line may be wider than the terminal
    std::vector<std::string> lines;
    for (auto & l : r.out) {
        if (display_width(l) <= r.width) lines.push_back(l);
        else for (auto & part : wrap(l, r.width)) lines.push_back(part);
    }
    return lines;
}
