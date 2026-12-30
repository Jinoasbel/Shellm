# PROJECT_X (v0.1)

Shows `llama-cli` answers as rendered markdown, right in the terminal, on every turn of a chat.

```sh
project_x llama-cli -m model.gguf      # instead of: llama-cli -m model.gguf
```

## Build

Needs CMake 3.18+, a C++17 compiler, git, and network access on the first configure (to fetch
[md4c](https://github.com/mity/md4c), the markdown parser).

Linux or macOS:

```sh
cmake -B build
cmake --build build
./build/project_x llama-cli -m model.gguf
```

Windows with Visual Studio (MSVC):

```bat
cmake -B build
cmake --build build --config Release
build\Release\project_x.exe llama-cli -m model.gguf
```

`llama-cli` must be on your `PATH`, or give its full path.

Try it without a model (Linux/macOS): `./build/project_x tests/fake-llama-cli.py`
Render a saved file: `project_x --render answer.md`

## What gets rendered

Headings, bold, italic, strikethrough, inline code, links, nested and task lists, quotes,
tables, rules and fenced code blocks. Answers stream as they are generated.

LaTeX maths (`$…$`, `$$…$$`, `\(…\)`, `\[…\]`) is shown as Unicode text: Greek letters and symbols,
superscripts and subscripts, roots and accents. In display maths, fractions are stacked and
matrices, cases and aligned equations are laid out over several lines.

See a sample: `./build/project_x --render tests/math.md`

## How it works

`llama-cli` colours your input and then resets the colour; plain-coloured text after that is
treated as markdown. Finished blocks are printed once, and only the unfinished block is redrawn.

To capture the output, Linux and macOS run `llama-cli` inside a pseudo-terminal, because it
writes to the terminal device directly. On Windows it writes to stdout, so a pipe is used.

## On Windows

- Needs Windows 10 or later; Windows Terminal is recommended.
- With its output piped, `llama-cli` uses basic line input, so Tab completion is not available.
- `project_x` adds `--color on` to the command, which needs a current llama.cpp build.
- Text typed while an answer is still streaming may be echoed out of place.

## Limitations

- Colour must be on. On Linux/macOS, `--color off` disables rendering and older llama.cpp
  builds need `--color`.
- While one block is longer than the screen, only its tail is shown until it finishes.
- Maths is approximated with text. Where Unicode has no raised or lowered character you see
  `^(…)` or `_(…)`, and unknown commands are shown as written.
- No syntax highlighting yet. Reasoning (`[Start thinking]`) is left as plain text.
- Some emoji and complex scripts have terminal-dependent widths, which can misalign tables.
- Resizing the window while an answer streams can leave a few stray lines.
- When input or output is piped, `project_x` runs the command unchanged. On Linux/macOS, add
  `--simple-io --color off` to capture a `-st` answer with `>`, because `llama-cli` otherwise
  writes past the redirect.
