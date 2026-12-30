#pragma once
#include <string>
#include <string_view>
#include <vector>

// A piece of LaTeX maths taken out of the markdown before it is parsed.
struct MathSpan {
    std::string source;  // with delimiters, put back if it turns out to be code
    std::string body;
    bool display;
};

constexpr char32_t MATH_MARK = 0x100000;  // private-use characters that stand in for maths

std::string extract_math(std::string_view markdown, std::vector<MathSpan> & spans);
std::vector<std::string> latex_to_unicode(std::string_view latex, bool display);
