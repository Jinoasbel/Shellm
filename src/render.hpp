#pragma once
#include <string>
#include <string_view>
#include <vector>

// Render markdown into terminal lines (ANSI styled), none wider than `width`.
std::vector<std::string> render_markdown(std::string_view markdown, int width);

// Columns the text takes on screen; escape codes take none.
int display_width(std::string_view s);
