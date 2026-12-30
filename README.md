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
- No syntax highlighting or LaTeX maths yet. Reasoning (`[Start thinking]`) is left as plain text.
- Some emoji and complex scripts have terminal-dependent widths, which can misalign tables.
- Resizing the window while an answer streams can leave a few stray lines.
- When input or output is piped, `project_x` runs the command unchanged.

---
## format and add these contents
project_x sits between llama-cli and your screen, and has to do three things.

1. Capture the output. Normally you'd pipe one program into another (llama-cli | renderer). On Linux and macOS that fails, because llama-cli writes its chat text to /dev/tty, which means "the terminal itself", and so skips the pipe. So project_x creates a pseudo-terminal, a fake terminal with two ends. llama-cli thinks it has a real one, while project_x holds the other end. ssh and tmux use the same trick.

Linux/macOS:   keyboard → project_x → pseudo-terminal → llama-cli
               screen   ← project_x ← pseudo-terminal ← llama-cli

Windows:       keyboard ─────────────────────────────→ llama-cli
               screen   ← project_x ← pipe ←────────── llama-cli

Windows is simpler because llama-cli writes to ordinary output there, which a pipe can catch.

2. Find the answers. Terminals change colour when a program sends invisible codes, written here as ESC[...m. The stream from llama-cli looks roughly like this:

ESC[32m  > what is a pointer?     green: your input, left as is
ESC[0m   A **pointer** is ...     reset: the answer, rendered
ESC[35m  [ Prompt: ... t/s ]      magenta: timings, left as is
ESC[0m
ESC[32m  >                        green: your next turn

Looking for > alone wouldn't work, since an answer can contain > as a markdown quote.

3. Draw while it streams. An answer arrives a few characters at a time. If only this is **imp has arrived, the bold isn't closed yet, so the asterisks show for a moment. When ortant** arrives, project_x moves the cursor up, erases that unfinished block and draws it again, now in bold.

A blank line or a closing code fence usually means a block is finished, so it's printed for the last time. Redrawing the whole answer each time would be simpler, but lines that have scrolled off the screen can't be erased, so you'd get duplicates.

The weak point is step 2: it depends on how llama-cli currently colours things, so a future llama.cpp update could break it.