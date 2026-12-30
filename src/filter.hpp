#pragma once
#include <string>
#include <string_view>

// Sits between llama-cli and the terminal. llama-cli colours the prompt and the
// user's input, then resets; text in the default colour after that is markdown.
class Filter {
public:
    void resize(int rows, int cols) { rows_ = rows; cols_ = cols; }
    std::string feed(std::string_view bytes);  // returns what to write to the terminal
    std::string finish();                      // call when the program exits
    bool saw_prompt() const { return armed_; }
    bool reading_input() const { return in_input_; }
    bool at_prompt() const { return in_input_ && (tail_ == "> " || tail_ == ": "); }
    void input_sent() { tail_.clear(); }
    void set_external_echo() { external_echo_ = true; }  // typed input bypasses feed()

private:
    void text(std::string_view s);
    void escape(std::string_view seq);
    void update();       // commit finished blocks, redraw the unfinished one
    void end_segment();  // render whatever is left
    void emit_block(const std::string & markdown);
    void erase_preview();
    void fresh_line();

    std::string pending_;  // incomplete escape sequence or UTF-8 character
    std::string md_;       // markdown not yet committed to the screen
    std::string out_;
    std::string tail_;  // last two characters of plain text written
    bool armed_ = false;    // user input has been seen, so answers can follow
    bool colored_ = false;  // inside a colour set by the program
    bool at_line_start_ = true;
    bool in_input_ = false;
    bool external_echo_ = false;
    bool wrote_block_ = false;
    int preview_rows_ = 0;
    int rows_ = 24, cols_ = 80;
};
