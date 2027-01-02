#pragma once
#include "theme.hpp"

#include <string>
#include <string_view>
#include <vector>

// Render markdown into terminal lines (ANSI styled), none wider than `width`.
std::vector<std::string> render_markdown(std::string_view markdown, int width, const Theme & theme);

// Columns the text takes on screen; escape codes take none.
int display_width(std::string_view s);
// The character at s[at] as drawn: returns its length in bytes, sets its width.
size_t next_character(std::string_view s, size_t at, int & width);

// Emoji removed, or swapped for a plain symbol where one carries the meaning.
// at_gap: the text before s ends in a space or at the start of a line.
std::string without_emoji(std::string_view s, bool at_gap);
