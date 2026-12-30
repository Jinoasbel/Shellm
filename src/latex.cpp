// LaTeX maths to Unicode text. Display maths may span several lines.
#include "latex.hpp"
#include "render.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace
{

    using Rows = std::vector<std::vector<std::string>>;

    size_t utf8_len(unsigned char c) { return c < 0xc0 ? 1 : c < 0xe0 ? 2
                                                         : c < 0xf0   ? 3
                                                                      : 4; }
    bool space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
    bool alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
    bool alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

    // ---- symbols --------------------------------------------------------------

    std::map<std::string, std::string> pairs(const char *list)
    {
        std::map<std::string, std::string> m;
        std::istringstream in(list);
        std::string key, value;
        while (in >> key >> value)
            m[key] = value;
        return m;
    }

    // letter-like: a following space is not printed (\pi r -> πr)
    const auto LETTERS = pairs(
        "alpha α beta β gamma γ delta δ epsilon ε varepsilon ε zeta ζ eta η theta θ vartheta ϑ iota ι "
        "kappa κ lambda λ mu μ nu ν xi ξ pi π rho ρ sigma σ tau τ upsilon υ phi φ varphi φ chi χ psi ψ "
        "omega ω Gamma Γ Delta Δ Theta Θ Lambda Λ Xi Ξ Pi Π Sigma Σ Phi Φ Psi Ψ Omega Ω "
        "partial ∂ nabla ∇ hbar ℏ ell ℓ");

    const auto SYMBOLS = pairs(
        "times × cdot ⋅ div ÷ pm ± mp ∓ leq ≤ le ≤ geq ≥ ge ≥ neq ≠ ne ≠ approx ≈ equiv ≡ sim ∼ "
        "simeq ≃ cong ≅ propto ∝ ll ≪ gg ≫ infty ∞ sum ∑ prod ∏ int ∫ iint ∬ iiint ∭ oint ∮ "
        "to → rightarrow → leftarrow ← gets ← Rightarrow ⇒ Leftarrow ⇐ leftrightarrow ↔ "
        "Leftrightarrow ⇔ implies ⟹ iff ⟺ mapsto ↦ longrightarrow ⟶ uparrow ↑ downarrow ↓ "
        "in ∈ notin ∉ ni ∋ subset ⊂ subseteq ⊆ supset ⊃ supseteq ⊇ cup ∪ cap ∩ setminus ∖ "
        "emptyset ∅ varnothing ∅ forall ∀ exists ∃ neg ¬ lnot ¬ land ∧ wedge ∧ lor ∨ vee ∨ "
        "oplus ⊕ otimes ⊗ circ ∘ bullet ∙ star ⋆ ast ∗ angle ∠ perp ⊥ parallel ∥ mid ∣ "
        "ldots … dots … cdots ⋯ vdots ⋮ ddots ⋱ prime ′ degree ° langle ⟨ rangle ⟩ lfloor ⌊ "
        "rfloor ⌋ lceil ⌈ rceil ⌉ vert | lvert | rvert | Vert ‖ lVert ‖ rVert ‖ lbrace { rbrace } "
        "lbrack [ rbrack ] backslash \\ colon : Re ℜ Im ℑ aleph ℵ therefore ∴ because ∵ triangle △ "
        "square □ blacksquare ■ checkmark ✓");

    const auto FUNCTIONS = pairs(
        "sin . cos . tan . cot . sec . csc . arcsin . arccos . arctan . sinh . cosh . tanh . log . "
        "ln . lg . exp . lim . max . min . sup . inf . det . dim . ker . gcd . deg . arg . Pr . mod .");

    const char *SUPER = "0⁰1¹2²3³4⁴5⁵6⁶7⁷8⁸9⁹+⁺-⁻=⁼(⁽)⁾aᵃbᵇcᶜdᵈeᵉfᶠgᵍhʰiⁱjʲkᵏlˡmᵐnⁿoᵒpᵖrʳsˢtᵗuᵘvᵛwʷxˣyʸzᶻTᵀ";
    const char *SUB = "0₀1₁2₂3₃4₄5₅6₆7₇8₈9₉+₊-₋=₌(₍)₎aₐeₑhₕiᵢjⱼkₖlₗmₘnₙoₒpₚrᵣsₛtₜuᵤvᵥxₓ";

    // x^(...) or x_(...) when Unicode has no raised or lowered form for every character
    std::string script(std::string s, bool super)
    {
        s.erase(std::remove(s.begin(), s.end(), ' '), s.end());
        if (s.empty())
            return "";
        if (super && (s == "∘" || s == "°"))
            return "°";
        if (super && s.find("′") == 0)
            return s;

        std::map<std::string, std::string> table;
        for (const char *p = super ? SUPER : SUB; *p;)
        {
            std::string key(1, *p++);
            size_t n = utf8_len(static_cast<unsigned char>(*p));
            table[key] = std::string(p, n);
            p += n;
        }
        table["−"] = table["-"];

        std::string mapped;
        size_t count = 0;
        bool ok = true;
        for (size_t i = 0; i < s.size(); ++count)
        {
            size_t n = utf8_len(static_cast<unsigned char>(s[i]));
            auto it = table.find(s.substr(i, n));
            if (it == table.end())
                ok = false;
            else
                mapped += it->second;
            i += n;
        }
        if (ok)
            return mapped;
        return std::string(super ? "^" : "_") + (count == 1 ? s : "(" + s + ")");
    }

    // would "a/b" or "√x" be misread without parentheses?
    bool needs_parens(std::string s, bool tight)
    {
        for (const char *op : {" ", "+", "-", "−", "=", "/", "<", ">", ",", "±", "×", "⋅", "≤", "≥"})
            if (s.find(op) != std::string::npos)
                return true;
        if (!tight || s.find_first_not_of("0123456789.") == std::string::npos)
            return false;
        for (const char *d : {"d", "∂", "Δ"}) // dx and ∂x read as one thing
            if (s.size() > std::string(d).size() && s.find(d) == 0)
            {
                s.erase(0, std::string(d).size());
                break;
            }
        size_t bases = 0;
        for (size_t i = 0; i < s.size();)
        {
            std::string c = s.substr(i, utf8_len(static_cast<unsigned char>(s[i])));
            if (std::string(SUPER + 1).find(c) == std::string::npos && std::string(SUB + 1).find(c) == std::string::npos)
                ++bases;
            else if (alnum(c[0]))
                ++bases;
            i += c.size();
        }
        return bases > 1;
    }

    std::string wrap_parens(const std::string &s, bool tight) { return needs_parens(s, tight) ? "(" + s + ")" : s; }

    // ---- two-dimensional layout -----------------------------------------------

    struct Box
    {
        std::vector<std::string> lines{""};
        size_t base = 0; // the line that surrounding text sits on

        Box() = default;
        explicit Box(std::string s) : lines{std::move(s)} {}
        int width() const
        {
            int w = 0;
            for (auto &l : lines)
                w = std::max(w, display_width(l));
            return w;
        }
    };

    std::string pad(const std::string &s, int width, int align)
    { // 0 left, 1 centre, 2 right
        int room = std::max(0, width - display_width(s));
        int left = align == 2 ? room : align == 1 ? room / 2
                                                  : 0;
        return std::string(left, ' ') + s + std::string(room - left, ' ');
    }

    void append(Box &a, const Box &b)
    { // side by side, baselines level
        size_t above = std::max(a.base, b.base);
        size_t below = std::max(a.lines.size() - a.base, b.lines.size() - b.base);
        int width = a.width();
        std::vector<std::string> lines(above + below);
        for (size_t y = 0; y < lines.size(); ++y)
        {
            size_t i = y + a.base - above, j = y + b.base - above; // wraps round when above the box
            lines[y] = pad(i < a.lines.size() ? a.lines[i] : "", width, 0) + (j < b.lines.size() ? b.lines[j] : "");
        }
        a.lines = lines;
        a.base = above;
    }

    // a bracket as tall as what it encloses, drawn with box lines that join up between rows
    Box bracket(const std::string &d, size_t height, size_t base)
    {
        Box box(d == "." ? "" : d);
        if (height < 2 || d == ".")
            return box;
        std::string top = d, mid = d, bot = d; // anything else is repeated on every row
        if (d == "(" || d == "[" || d == "{")
        {
            top = "┌";
            mid = "│";
            bot = "└";
        }
        else if (d == ")" || d == "]" || d == "}")
        {
            top = "┐";
            mid = "│";
            bot = "┘";
        }
        else if (d == "⌈")
        {
            top = "┌";
            mid = bot = "│";
        }
        else if (d == "⌉")
        {
            top = "┐";
            mid = bot = "│";
        }
        else if (d == "⌊")
        {
            top = mid = "│";
            bot = "└";
        }
        else if (d == "⌋")
        {
            top = mid = "│";
            bot = "┘";
        }
        else if (d == "|")
        {
            top = mid = bot = "│";
        }
        else if (d == "‖")
        {
            top = mid = bot = "║";
        }
        box.lines.assign(height, mid);
        box.lines.front() = top;
        box.lines.back() = bot;
        if (height > 2 && d == "{")
            box.lines[height / 2] = "┤";
        if (height > 2 && d == "}")
            box.lines[height / 2] = "├";
        box.base = base;
        return box;
    }

    Box fence(const std::string &open, const Box &inner, const std::string &close)
    {
        Box box = bracket(open, inner.lines.size(), inner.base);
        Box gap(inner.lines.size() > 1 ? " " : ""); // breathing room inside tall brackets
        if (open != ".")
            append(box, gap);
        append(box, inner);
        if (close != ".")
            append(box, gap);
        append(box, bracket(close, inner.lines.size(), inner.base));
        return box;
    }

    // split at \\ and & that are not inside braces or a nested environment
    Rows split(std::string_view s)
    {
        Rows rows(1, std::vector<std::string>(1));
        int depth = 0;
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s.compare(i, 7, "\\begin{") == 0)
                ++depth;
            if (s.compare(i, 5, "\\end{") == 0)
                --depth;
            if (depth == 0 && s.compare(i, 2, "\\\\") == 0)
            {
                rows.emplace_back(1);
                ++i;
                if (i + 1 < s.size() && s[i + 1] == '[')
                    i = std::min(s.find(']', i + 1), s.size() - 1); // \\[4pt]
            }
            else if (depth == 0 && s[i] == '&')
            {
                rows.back().emplace_back();
            }
            else
            {
                if (s[i] == '{')
                    ++depth;
                if (s[i] == '}')
                    --depth;
                rows.back().back() += s[i];
                if (s[i] == '\\' && i + 1 < s.size())
                    rows.back().back() += s[++i];
            }
        }
        while (rows.size() > 1 && rows.back().size() == 1 && rows.back()[0].find_first_not_of(" \n\t") == std::string::npos)
            rows.pop_back();
        return rows;
    }

    // ---- parser ---------------------------------------------------------------

    class Parser
    {
    public:
        Parser(std::string_view s, bool display) : s_(s), display_(display) {}

        Box run()
        {
            Box out;
            while (i_ < s_.size())
            {
                append(out, sequence());
                if (i_ < s_.size())
                    i_ += at("\\right") ? 6 : 1; // stray closer
            }
            return out;
        }

        static Box grid(const Rows &rows, bool display, bool equations)
        {
            size_t cols = 0;
            for (auto &r : rows)
                cols = std::max(cols, r.size());
            std::vector<std::vector<Box>> cells;
            std::vector<int> width(cols, 0);
            for (auto &r : rows)
            {
                cells.emplace_back(cols);
                for (size_t c = 0; c < r.size(); ++c)
                {
                    size_t from = r[c].find_first_not_of(" \n\t"), to = r[c].find_last_not_of(" \n\t");
                    if (from == std::string::npos)
                        continue;
                    cells.back()[c] = Parser(std::string_view(r[c]).substr(from, to - from + 1), display).run();
                    width[c] = std::max(width[c], cells.back()[c].width());
                }
            }
            Box out;
            out.lines.clear();
            for (auto &row : cells)
            {
                Box line;
                for (size_t c = 0; c < cols; ++c)
                {
                    // equations line up at the & signs
                    int align = !equations ? 0 : cols > 1 && c % 2 == 0 ? 2
                                                                        : 0;
                    Box cell = row[c];
                    for (auto &l : cell.lines)
                        l = pad(l, width[c], align);
                    if (c)
                        append(line, Box(equations ? " " : "  "));
                    append(line, cell);
                }
                out.lines.insert(out.lines.end(), line.lines.begin(), line.lines.end());
            }
            out.base = (out.lines.size() - 1) / 2;
            return out;
        }

    private:
        std::string_view s_;
        size_t i_ = 0;
        bool display_;

        bool at(const char *word) const
        {
            std::string_view w(word);
            return s_.compare(i_, w.size(), w) == 0 && (i_ + w.size() >= s_.size() || !alpha(s_[i_ + w.size()]));
        }
        void skip_space()
        {
            while (i_ < s_.size() && space(s_[i_]))
                ++i_;
        }

        Box sequence()
        { // up to the end, a closing brace or \right
            Box out, last;
            while (i_ < s_.size() && s_[i_] != '}' && !at("\\right"))
            {
                char c = s_[i_];
                if (c == '^' || c == '_')
                {
                    ++i_;
                    std::string mark = script(argument(), c == '^');
                    std::string &line = c == '^' ? last.lines.front() : last.lines.back();
                    line = (last.lines.size() > 1 ? pad(line, last.width(), 0) : line) + mark;
                    continue;
                }
                if (space(c))
                {
                    skip_space();
                    if (i_ < s_.size() && (s_[i_] == '^' || s_[i_] == '_'))
                        continue;
                    append(out, last);
                    last = Box(" ");
                    continue;
                }
                append(out, last);
                last = atom();
            }
            append(out, last);
            return out;
        }

        Box next()
        {
            skip_space();
            return i_ < s_.size() ? atom() : Box();
        }

        std::string argument()
        { // the next group or token, on one line
            bool display = display_;
            display_ = false;
            std::string s = next().lines[0];
            display_ = display;
            return s;
        }

        std::string raw_argument()
        { // text of a {...} group, unparsed
            skip_space();
            if (i_ >= s_.size() || s_[i_] != '{')
                return "";
            size_t start = ++i_;
            for (int depth = 1; i_ < s_.size(); ++i_)
            {
                if (s_[i_] == '{')
                    ++depth;
                if (s_[i_] == '}' && --depth == 0)
                    break;
            }
            std::string raw(s_.substr(start, i_ - start));
            if (i_ < s_.size())
                ++i_;
            return raw;
        }

        std::string delimiter()
        {
            std::string d = next().lines[0];
            return d.empty() ? "." : d;
        }

        Box atom()
        {
            char c = s_[i_];
            if (c == '{')
            {
                ++i_;
                Box b = sequence();
                if (i_ < s_.size() && s_[i_] == '}')
                    ++i_;
                return b;
            }
            if (c == '\\')
                return command();
            ++i_;
            if (c == '~')
                return Box(" ");
            if (c == '&')
                return Box();
            if (c == '\'')
                return Box("′");
            size_t n = utf8_len(static_cast<unsigned char>(c));
            std::string ch(s_.substr(i_ - 1, n));
            i_ += ch.size() - 1;
            return Box(ch);
        }

        Box command()
        {
            ++i_; // the backslash
            std::string name;
            while (i_ < s_.size() && alpha(s_[i_]))
                name += s_[i_++];
            if (name.empty() && i_ < s_.size())
                name = s_[i_++];

            if (name.size() == 1 && std::string("{}%$&#_").find(name) != std::string::npos)
                return Box(name);
            if (name == "," || name == ":" || name == ";" || name == " " || name == "\\")
                return Box(" ");
            if (name == "!")
                return Box();
            if (name == "|")
                return Box("‖");
            if (name == "quad")
                return Box("  ");
            if (name == "qquad")
                return Box("    ");

            if (name == "frac" || name == "dfrac" || name == "tfrac" || name == "cfrac")
            {
                if (!display_ || name == "tfrac")
                {
                    std::string num = argument(), den = argument();
                    return Box(wrap_parens(num, false) + "/" + wrap_parens(den, true));
                }
                Box num = next(), den = next(), out;
                int w = std::max(num.width(), den.width());
                out.lines.clear();
                for (auto &l : num.lines)
                    out.lines.push_back(pad(l, w, 1));
                out.base = out.lines.size();
                std::string rule;
                for (int k = 0; k < w; ++k)
                    rule += "─";
                out.lines.push_back(rule);
                for (auto &l : den.lines)
                    out.lines.push_back(pad(l, w, 1));
                return out;
            }
            if (name == "sqrt")
            {
                std::string degree;
                skip_space();
                if (i_ < s_.size() && s_[i_] == '[')
                {
                    size_t end = std::min(s_.find(']', i_), s_.size());
                    degree = s_.substr(i_ + 1, end - i_ - 1);
                    i_ = std::min(end + 1, s_.size());
                }
                std::string root = degree.empty() ? "√" : degree == "3" ? "∛"
                                                      : degree == "4"   ? "∜"
                                                                        : script(degree, true) + "√";
                return Box(root + wrap_parens(argument(), true));
            }
            if (name == "binom")
            {
                std::string n = argument(), k = argument();
                return Box("C(" + n + ", " + k + ")");
            }

            static const auto ACCENTS = pairs(
                "hat \u0302 widehat \u0302 bar \u0304 overline \u0305 vec \u20d7 dot \u0307 ddot \u0308 "
                "tilde \u0303 widetilde \u0303 underline \u0332");
            auto accent = ACCENTS.find(name);
            if (accent != ACCENTS.end())
            {
                std::string in = argument(), out;
                bool every = name == "overline" || name == "underline";
                for (size_t k = 0; k < in.size();)
                {
                    size_t n = utf8_len(static_cast<unsigned char>(in[k]));
                    out += in.substr(k, n);
                    if (every || k == 0)
                        out += accent->second;
                    k += n;
                }
                return Box(out);
            }
            if (name == "mathbb")
            {
                static const auto BOLD = pairs("R ℝ N ℕ Z ℤ Q ℚ C ℂ P ℙ H ℍ E 𝔼 F 𝔽 1 𝟙");
                std::string in = argument();
                auto it = BOLD.find(in);
                return Box(it == BOLD.end() ? in : it->second);
            }
            if (name.compare(0, 4, "text") == 0 && name != "textstyle")
            {
                std::string raw = raw_argument();
                raw.erase(std::remove(raw.begin(), raw.end(), '\\'), raw.end());
                return Box(raw);
            }
            if (name == "mathrm" || name == "mathbf" || name == "mathit" || name == "mathsf" || name == "mathtt" ||
                name == "mathcal" || name == "boldsymbol" || name == "operatorname" || name == "mbox")
                return next();
            if (name == "boxed")
                return fence("[", next(), "]");

            if (name == "left")
            {
                std::string open = delimiter();
                Box inner = sequence();
                std::string close = ".";
                if (at("\\right"))
                {
                    i_ += 6;
                    close = delimiter();
                }
                return fence(open, inner, close);
            }
            if (name == "begin")
                return environment(raw_argument());
            if (name == "label")
            {
                raw_argument();
                return Box();
            }
            if (name == "tag")
                return Box("  (" + argument() + ")");
            for (const char *skip : {"displaystyle", "textstyle", "limits", "nolimits", "nonumber", "notag", "big",
                                     "Big", "bigg", "Bigg", "bigl", "bigr", "Bigl", "Bigr", "middle"})
                if (name == skip)
                    return Box();

            auto letter = LETTERS.find(name);
            if (letter != LETTERS.end())
            {
                skip_space_before_letter();
                return Box(letter->second);
            }
            auto symbol = SYMBOLS.find(name);
            if (symbol != SYMBOLS.end())
                return Box(symbol->second);
            if (FUNCTIONS.count(name))
                return Box(name);

            // unknown: show it as written, so that nothing is lost
            std::string out = "\\" + name;
            if (i_ < s_.size() && s_[i_] == '{')
                out += "{" + argument() + "}";
            return Box(out);
        }

        void skip_space_before_letter()
        {
            size_t j = i_;
            while (j < s_.size() && space(s_[j]))
                ++j;
            if (j < s_.size() && (alnum(s_[j]) || s_[j] == '^' || s_[j] == '_'))
                i_ = j;
        }

        Box environment(const std::string &name)
        {
            std::string end = "\\end{" + name + "}";
            size_t stop = std::min(s_.find(end, i_), s_.size());
            std::string_view body = s_.substr(i_, stop - i_);
            i_ = std::min(stop + end.size(), s_.size());
            if (name == "array" && !body.empty() && body[0] == '{')
                body.remove_prefix(std::min(body.find('}') + 1, body.size()));

            static const auto OPEN = pairs("pmatrix ( bmatrix [ Bmatrix { vmatrix | Vmatrix ‖ cases {");
            static const auto CLOSE = pairs("pmatrix ) bmatrix ] Bmatrix } vmatrix | Vmatrix ‖");
            bool matrix = name.find("matrix") != std::string::npos || name == "array" || name == "cases";
            std::string open = OPEN.count(name) ? OPEN.at(name) : ".";
            std::string close = CLOSE.count(name) ? CLOSE.at(name) : ".";
            Rows rows = split(body);
            if (display_)
                return fence(open, grid(rows, true, !matrix), close);

            std::string flat;
            for (size_t r = 0; r < rows.size(); ++r)
            {
                if (r)
                    flat += "; ";
                for (size_t c = 0; c < rows[r].size(); ++c)
                {
                    std::string cell = grid({{rows[r][c]}}, false, false).lines[0];
                    if (c && !cell.empty())
                        flat += name == "cases" ? ", " : " ";
                    flat += cell;
                }
            }
            return fence(open, Box(flat), close);
        }
    };

} // namespace

std::vector<std::string> latex_to_unicode(std::string_view latex, bool display)
{
    Box box;
    if (display)
    {
        box = Parser::grid(split(latex), true, true);
    }
    else
    {
        box = Parser(latex, false).run();
    }
    for (auto &l : box.lines)
    {
        l.erase(l.find_last_not_of(' ') + 1);
        if (!display)
            l.erase(0, std::min(l.find_first_not_of(' '), l.size()));
    }
    return box.lines;
}

std::string extract_math(std::string_view md, std::vector<MathSpan> &spans)
{
    std::string out;
    size_t i = 0;
    const size_t n = md.size(), none = std::string_view::npos;
    auto take = [&](size_t end)
    {
        end = std::min(end, n);
        out += md.substr(i, end - i);
        i = end;
    };
    auto add = [&](size_t body, size_t close, size_t end, bool display)
    {
        size_t line = md.rfind('\n', i);
        line = line == none ? 0 : line + 1;
        bool quoted = md.substr(line, i - line).find_first_not_of(' ') != none &&
                      md[md.find_first_not_of(' ', line)] == '>';
        std::string tex;
        for (size_t k = body; k < close; ++k)
        {
            tex += md[k];
            if (quoted && md[k] == '\n')
                while (k + 1 < close && (md[k + 1] == '>' || md[k + 1] == ' '))
                    ++k;
        }
        spans.push_back({std::string(md.substr(i, end - i)), tex, display});
        char32_t cp = MATH_MARK + static_cast<char32_t>(spans.size() - 1);
        for (int shift : {18, 12, 6, 0})
            out += static_cast<char>(shift == 18 ? 0xf0 | (cp >> 18) : 0x80 | ((cp >> shift) & 0x3f));
        i = end;
    };
    auto display = [&](size_t body, const std::string &closer) { // false if not closed
        size_t close = md.find(closer, body);
        if (close == none || md.substr(body, close - body).find("\n```") != none)
            return false;
        if (closer == "\\]" && md.substr(body, close - body).find_first_of("\\^_=+-*/<>") == none)
            return false;
        add(body, close, close + closer.size(), true);
        return true;
    };

    while (i < n)
    {
        char c = md[i];
        if (i == 0 || md[i - 1] == '\n')
        { // fenced code stays as it is
            size_t k = std::min(md.find_first_not_of(" >", i), n);
            if (md.compare(k, 3, "```") == 0 || md.compare(k, 3, "~~~") == 0)
            {
                std::string fence(md.substr(k, 3));
                size_t end = md.find('\n', k);
                while (end != none)
                {
                    size_t t = std::min(md.find_first_not_of(" >", end + 1), n);
                    end = md.find('\n', end + 1);
                    if (md.compare(t, 3, fence) == 0)
                        break;
                }
                take(end == none ? n : end);
                continue;
            }
        }
        if (c == '`')
        { // inline code: skip to a run of the same length
            size_t run = std::min(md.find_first_not_of('`', i), n) - i;
            size_t end = i + run;
            for (size_t k = md.find('`', end); k != none; k = md.find('`', k))
            {
                size_t len = std::min(md.find_first_not_of('`', k), n) - k;
                k += len;
                if (len == run)
                {
                    end = k;
                    break;
                }
            }
            take(end);
        }
        else if (md.compare(i, 7, "http://") == 0 || md.compare(i, 8, "https://") == 0)
        {
            take(md.find_first_of(" \n)>", i));
        }
        else if (c == '\\' && i + 1 < n)
        {
            if (md[i + 1] == '[' && display(i + 2, "\\]"))
                continue;
            if (md[i + 1] == '(')
            {
                size_t close = md.find("\\)", i + 2);
                if (close != none && md.substr(i, close - i).find("\n\n") == none)
                {
                    add(i + 2, close, close + 2, false);
                    continue;
                }
            }
            if (md.compare(i, 7, "\\begin{") == 0)
            { // environment with no $$ around it
                size_t brace = md.find('}', i);
                std::string name(md.substr(i + 7, brace == none ? 0 : brace - i - 7));
                if (name.find("matrix") != none || name.find("align") == 0 || name.find("equation") == 0 ||
                    name.find("gather") == 0 || name == "cases")
                {
                    std::string end = "\\end{" + name + "}";
                    size_t close = md.find(end, i);
                    if (close != none)
                    {
                        add(i, close + end.size(), close + end.size(), true);
                        continue;
                    }
                }
            }
            take(i + 2); // any other escape, including \$
        }
        else if (c == '$' && i + 1 < n && md[i + 1] == '$')
        {
            if (!display(i + 2, "$$"))
                take(i + 2);
        }
        else if (c == '$' && i + 1 < n && !space(md[i + 1]))
        {
            // $x$, but not prices or shell variables: "$5 and $10", "$HOME/$USER"
            size_t k = i + 1;
            while (k < n && md[k] != '$' && md[k] != '\n')
                k += md[k] == '\\' ? 2 : 1;
            if (k < n && md[k] == '$' && !space(md[k - 1]) && (k + 1 >= n || !alnum(md[k + 1])))
                add(i + 1, k, k + 1, false);
            else
                take(i + 1);
        }
        else
        {
            take(i + 1);
        }
    }
    return out;
}