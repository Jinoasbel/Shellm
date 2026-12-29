#!/usr/bin/env python3
"""Imitates llama-cli's terminal output, so project_x can be tried without a model.

    ./build/project_x tests/fake-llama-cli.py
"""
import sys, time

GREEN, GRAY, MAGENTA, RESET = "\033[1m\033[32m", "\033[90m", "\033[35m", "\033[0m"
ANSWER = """## Streaming test

Some **bold text that is split
across lines** and a > sign. Unicode: தமிழ், 中文, café ✅

> quoted line
> another quoted line

""" + "\n".join(f"{i}. list item number {i}" for i in range(1, 13)) + """

```cpp
""" + "\n".join(f"int value_{i} = {i};" for i in range(1, 13)) + """

// after a blank line inside the fence
```

| a | b |
|---|---|
| a rather long cell that has to wrap inside a narrow terminal window | x |

The end.
"""

def out(s):
    sys.stdout.write(s)
    sys.stdout.flush()

def main():
    old = "--old" in sys.argv  # llama-completion prints "> " before the colour
    out("banner with **stars** that must stay raw\n")
    turn = 0
    while True:
        out("\n> " + GREEN if old else GREEN + "\n> ")
        line = sys.stdin.readline()
        out(RESET)
        if not line or line.strip() == "/exit":
            break
        turn += 1
        if turn == 1:
            out(GRAY + "\n[Start thinking]\n\nraw *thoughts*\n[End thinking]\n\n" + RESET)
        data = (ANSWER if turn == 1 else f"Answer **{turn}**.\n").encode()
        for i in range(0, len(data), 3):  # splits UTF-8 characters on purpose
            sys.stdout.buffer.write(data[i:i + 3])
            sys.stdout.flush()
            time.sleep(0.004)
        out(MAGENTA + "\n[ timings ]\n" + RESET)
    out("\nbye\n")
    sys.exit(3)

main()
