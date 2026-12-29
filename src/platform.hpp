#pragma once

// The operating-system specific part: platform_posix.cpp or platform_windows.cpp.
namespace platform {
void setup();    // UTF-8 support for the terminal
void restore();  // undo setup()
bool terminal_size(int & rows, int & cols);
int run(char ** command);  // run command, rendering its markdown; returns its exit code
}
