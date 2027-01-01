#pragma once

// Elements whose colour can be set, named after their HTML tags: --ch1, --cp, ...
enum Element {
    EL_H1, EL_H2, EL_H3, EL_H4, EL_H5, EL_H6, EL_P, EL_B, EL_I, EL_CODE, EL_PRE, EL_A, EL_LI, EL_QUOTE, EL_TABLE,
    ELEMENTS
};

inline constexpr const char * ELEMENT_NAMES[ELEMENTS] = {"h1", "h2", "h3", "h4", "h5", "h6", "p",     "b",
                                                         "i",  "code", "pre", "a",  "li", "quote", "table"};

struct Theme {
    int color[ELEMENTS];  // 0xRRGGBB, or -1 for the built-in colour
    bool emoji = true;
    Theme() {
        for (int & c : color) c = -1;
    }
};
