#pragma once
#include "theme.hpp"

#include <string>
#include <string_view>
#include <vector>

// Render markdown into terminal lines (ANSI styled), none wider than `width`.
std::vector<std::string> render_markdown(std::string_view markdown, int width, const Theme & theme);

// Columns the text takes on screen; escape codes take none.
int display_width(std::string_view s);

// Emoji removed, or swapped for a plain symbol where one carries the meaning.
// at_gap: the text before s ends in a space or at the start of a line.
std::string without_emoji(std::string_view s, bool at_gap);
