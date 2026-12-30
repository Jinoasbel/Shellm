#include "render.hpp"
#include "latex.hpp"

#include <md4c.h>

#include <algorithm>
#include <cstdlib>
#ifndef _WIN32
#include <cwchar>
#endif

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

int char_width(char32_t cp) {
#ifdef _WIN32
    // no wcwidth() here: the common zero-width and double-width ranges
    static const char32_t zero[][2] = {
        {0x0300, 0x036F}, {0x0591, 0x05C7}, {0x064B, 0x065F}, {0x0901, 0x0902}, {0x093C, 0x093C},
        {0x0941, 0x0948}, {0x094D, 0x094D}, {0x0BC0, 0x0BC0}, {0x0BCD, 0x0BCD}, {0x0E31, 0x0E31},
        {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x200B, 0x200F}, {0x20D0, 0x20FF}, {0xFE00, 0xFE0F},
        {0xFE20, 0xFE2F}, {0x1F3FB, 0x1F3FF}};
    static const char32_t wide[][2] = {
        {0x1100, 0x115F}, {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x2614, 0x2615}, {0x26A1, 0x26A1},
        {0x2705, 0x2705}, {0x2728, 0x2728}, {0x274C, 0x274C}, {0x2753, 0x2757}, {0x2B50, 0x2B55},
        {0x2E80, 0x303E}, {0x3041, 0x33FF}, {0x3400, 0x4DBF}, {0x4E00, 0x9FFF}, {0xA000, 0xA4CF},
        {0xAC00, 0xD7A3}, {0xF900, 0xFAFF}, {0xFE30, 0xFE4F}, {0xFF00, 0xFF60}, {0xFFE0, 0xFFE6},
        {0x1F300, 0x1F64F}, {0x1F680, 0x1F6FF}, {0x1F900, 0x1F9FF}, {0x20000, 0x3FFFD}};
    for (auto & r : zero) if (cp >= r[0] && cp <= r[1]) return 0;
    for (auto & r : wide) if (cp >= r[0] && cp <= r[1]) return 2;
    return 1;
#else
    int w = wcwidth(static_cast<wchar_t>(cp));
    return w < 0 ? 1 : w;
#endif
}

// styles still switched on at the end of s
std::string active_style(std::string_view s) {
    std::string style;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\x1b') continue;
        std::string seq(s.substr(i, esc_len(s, i)));
        if (seq == RESET) style.clear(); else style += seq;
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
        char32_t cp;
        size_t n = decode(s, i, cp);
        int cw = char_width(cp);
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
        styles.push_back("\x1b[" + sgr + "m");
        text += styles.back();
    }

    void pop_style() {
        if (!styles.empty()) styles.pop_back();
        text += RESET;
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
            auto parts = wrap("\x1b[33m" + line, avail());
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
        bool multiline = false;
        for (auto & r : rows) {
            cells.emplace_back(cols);
            for (size_t c = 0; c < r.size(); ++c) {
                cells.back()[c] = wrap(r[c], w[c]);
                multiline |= cells.back()[c].size() > 1;
            }
        }

        auto rule = [&](const char * left, const char * mid, const char * right) {
            std::string s = left;
            for (size_t c = 0; c < cols; ++c) s += repeat("─", w[c] + 2) + (c + 1 < cols ? mid : right);
            emit(dim(s));
        };
        rule("┌", "┬", "┐");
        for (size_t r = 0; r < cells.size(); ++r) {
            size_t height = 1;
            for (auto & cell : cells[r]) height = std::max(height, cell.size());
            for (size_t k = 0; k < height; ++k) {
                std::string line = dim("│");
                for (size_t c = 0; c < cols; ++c) {
                    std::string s = k < cells[r][c].size() ? cells[r][c][k] : "";
                    int pad = std::max(0, w[c] - display_width(s));
                    int align = c < aligns.size() ? aligns[c] : 0;
                    int left = align == MD_ALIGN_RIGHT ? pad : align == MD_ALIGN_CENTER ? pad / 2 : 0;
                    if (r == 0) s = "\x1b[1m" + s + RESET;
                    line += " " + std::string(left, ' ') + s + std::string(pad - left, ' ') + " " + dim("│");
                }
                emit(line);
            }
            if (r + 1 < cells.size() && (r == 0 || multiline)) rule("├", "┼", "┤");
        }
        rule("└", "┴", "┘");
    }
};

int enter_block(MD_BLOCKTYPE type, void * detail, void * ud) {
    auto & r = *static_cast<Renderer *>(ud);
    switch (type) {
        case MD_BLOCK_QUOTE:
            r.flush();
            r.prefixes.push_back({dim("│ "), dim("│ ")});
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
            r.prefixes.push_back({"\x1b[36m" + marker + RESET, std::string(display_width(marker), ' ')});
            break;
        }
        case MD_BLOCK_HR:
            r.flush();
            r.emit(dim(repeat("─", r.avail())));
            break;
        case MD_BLOCK_H: {
            r.flush();
            unsigned level = static_cast<MD_BLOCK_H_DETAIL *>(detail)->level;
            r.push_style(level == 1 ? "1;4;35" : level == 2 ? "1;4;36" : "1;36");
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
        case MD_SPAN_EM: r.push_style("3"); break;
        case MD_SPAN_STRONG: r.push_style("1"); break;
        case MD_SPAN_DEL: r.push_style("9"); break;
        case MD_SPAN_CODE: r.push_style("36"); break;
        case MD_SPAN_A: {
            auto & href = static_cast<MD_SPAN_A_DETAIL *>(detail)->href;
            r.push_style("4;34");
            r.links.push_back({std::string(href.text, href.size), r.text.size()});
            break;
        }
        case MD_SPAN_IMG: r.text += "[image: "; break;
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
            if (shown != link.first && "mailto:" + shown != link.first) r.text += " " + dim("(" + link.first + ")");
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
        else if (r.text.empty() || r.text.back() != '\n') r.text += "\n";
    } else if (type == MD_TEXT_ENTITY && !r.in_code) {
        r.text += entity(v);
    } else {
        std::string & dest = r.in_code ? r.code : r.text;
        for (size_t i = 0; i < v.size();) {
            char32_t cp;
            size_t len = decode(v, i, cp);
            if (cp >= MATH_MARK && cp - MATH_MARK < r.math.size())
                r.add_math(dest, r.math[cp - MATH_MARK], r.in_code || type == MD_TEXT_CODE);
            else if (r.in_code || static_cast<unsigned char>(v[i]) >= 32)
                dest += v.substr(i, len);
            i += len;
        }
    }
    return 0;
}

}  // namespace

int display_width(std::string_view s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\x1b') { i += esc_len(s, i); continue; }
        char32_t cp;
        i += decode(s, i, cp);
        w += char_width(cp);
    }
    return w;
}

std::vector<std::string> render_markdown(std::string_view markdown, int width) {
    Renderer r;
    r.width = std::max(width, 20);

    MD_PARSER parser = {};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML;  // NOHTML keeps <tags> visible
    parser.enter_block = enter_block;
    parser.leave_block = leave_block;
    parser.enter_span = enter_span;
    parser.leave_span = leave_span;
    parser.text = on_text;
    std::string source = extract_math(markdown, r.math);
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
