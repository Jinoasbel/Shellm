#pragma once
#include "config.hpp"

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

// Sits between llama-cli and the terminal. llama-cli colours the prompt and the
// user's input, then resets; text in the default colour after that is markdown.
class Filter {
public:
    void configure(const Config & config) { config_ = config; }
    void resize(int rows, int cols) { rows_ = rows; cols_ = cols; }
    std::string feed(std::string_view bytes);  // returns what to write to the terminal
    std::string finish();                      // call when the program exits
    bool waiting() const { return hidden_ || stale_; }  // call tick() again soon
    std::string tick();                                 // work that has become due
    bool saw_prompt() const { return armed_; }
    bool reading_input() const { return in_input_; }
    bool at_prompt() const { return in_input_ && (tail_ == "> " || tail_ == ": "); }
    void input_sent() { tail_.clear(); }
    void set_external_echo() { external_echo_ = true; }  // typed input bypasses feed()

private:
    using Clock = std::chrono::steady_clock;

    void text(std::string_view s);
    void escape(std::string_view seq);
    void release_held();  // a held magenta message: drop it if it is the timings
    void update();        // commit finished blocks, redraw the unfinished one
    void redraw(const std::vector<std::string> & lines);
    void spin();
    void end_segment();  // render whatever is left
    void emit_block(const std::string & markdown);
    void erase_preview();
    void fresh_line();
    std::string take();

    Config config_;
    std::string pending_;             // incomplete escape sequence or UTF-8 character
    std::string md_;                  // markdown not yet committed to the screen
    std::string held_;                // magenta text while timings are switched off
    std::string out_;
    std::string tail_;                // last two characters of plain text written
    std::vector<std::string> shown_;  // preview lines now on screen
    Clock::time_point previewed_, spun_;
    bool stale_ = false;    // new text is waiting for the next redraw
    bool holding_ = false;  // collecting into held_
    bool hidden_ = false;   // thinking is replaced by a spinner
    bool grey_ = false;     // thinking is being shown
    bool trim_ = false;     // drop blank lines that followed hidden thinking
    bool armed_ = false;    // user input has been seen, so answers can follow
    bool colored_ = false;  // inside a colour set by the program
    bool at_line_start_ = true;
    bool in_input_ = false;
    bool external_echo_ = false;
    bool wrote_block_ = false;
    int frame_ = 0;
    int rows_ = 24, cols_ = 80;
};
