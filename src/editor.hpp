#pragma once
#include <string>
#include <vector>

struct Key {
    enum Kind {
        Text, Enter, LineFeed, Backspace, Delete, Left, Right, Up, Down, Home, End,
        Interrupt, Eof, ClearLine, DeleteWord, ClearScreen
    };
    Kind kind = Text;
    std::string text;  // for Text; pasted text may hold newlines
    bool shift = false, ctrl = false, alt = false;
};

// Multi-line input at llama-cli's prompt. The platform code supplies keys and writes the output.
class Editor {
public:
    enum class Result { Editing, Submit, Exit };

    explicit Editor(bool ctrl_enter) : ctrl_enter_(ctrl_enter) {}
    void resize(int rows, int cols) { rows_ = rows; cols_ = cols; }
    std::string start(const std::string & prompt);  // the prompt is already on screen
    Result press(const Key & key, std::string & out);
    std::string redraw();                           // after a resize or other output
    const std::string & message() const { return buffer_; }

private:
    struct Row { size_t start, end; };  // a line on screen, as a byte range of buffer_

    std::vector<Row> layout() const;
    size_t row_of(const std::vector<Row> & rows) const;
    int margin(size_t row) const;  // columns taken by the prompt or the indent
    void draw(std::string & out, bool everything);
    void insert(const std::string & text);
    void erase(size_t from, size_t to);
    size_t previous(size_t at) const;
    size_t line_start(size_t at) const;
    size_t line_end(size_t at) const;
    void vertical(int step);
    Result submit(std::string & out);

    bool ctrl_enter_;
    std::string prompt_, buffer_, draft_;
    std::vector<std::string> history_;
    size_t cursor_ = 0, browsing_ = 0, top_ = 0, below_ = 0;  // below_: rows from the first drawn one to the cursor
    int rows_ = 24, cols_ = 80;
};

// the lines llama-cli must receive so that it puts `message` back together
std::string encode_for_llama(const std::string & message, bool multiline_flag);
