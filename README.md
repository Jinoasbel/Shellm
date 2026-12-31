<h1 align="center">shellm</h1>

<h2 align="center" style="word-spacing: 5px; letter-spacing: 5px">Shell + LLM</h2>

<h3 align="center" style="font-style: italic;">Render Markdown directly in your terminal while interacting with local LLMs.</h3>

---

<p align="left">
  <img src="https://img.shields.io/badge/Shellm-9a1ec7">
  <img src="https://img.shields.io/badge/C%2B%2B-17-blue">
  <img src="https://img.shields.io/badge/license-MIT-green">
  <img src="https://img.shields.io/badge/Windows%20%7C%20Linux%20%7C%20macOS-126967">
</p>



https://github.com/user-attachments/assets/4b2d9f64-619f-46fa-b35c-e03ce37a7ebe


## The Problem

Local LLMs have become increasingly capable, and inference engines such as [llama.cpp](https://github.com/ggml-org/llama.cpp) make running them locally more accessible than ever, with relatively low system resource requirements.

However, there is a usability problem: LLMs predominantly generate structured responses in Markdown. Traditional terminals do not natively render Markdown, meaning headings, tables, code blocks, lists, and other formatting elements appear as raw text.

Existing Markdown viewers generally require saving responses as `.md` files before rendering them. This becomes particularly inconvenient during interactive conversations, where responses are generated continuously rather than stored as individual files.


<p align="center">
<video src="https://youtu.be/jU_xg1LgRw8" width="100%" controls></video>
</p>

**Shellm addresses this gap by rendering Markdown directly inside the terminal as the LLM generates its response.**

## V 0.2.0

Shellm acts as a wrapper around `llama-cli`, intercepting its output and rendering Markdown directly in the terminal on every turn of an interactive conversation.

### Support for Math
<p align="center">
  <img src="res/SC1.png">
</p>
<p>
  <img src="res/SC2.png">
</p>

## Usage

```sh
shellm llama-cli -m model.gguf
```

Instead of invoking `llama-cli` directly:

```sh
llama-cli -m model.gguf
```

Shellm also supports rendering an existing Markdown file:

```sh
shellm --render answer.md
```

## Build

### Requirements

- CMake 3.18+
- C++17 compatible compiler
- Git
- Network access during the first configuration to fetch [md4c](https://github.com/mity/md4c), the Markdown parser.

### Linux / macOS

```sh
cmake -B build
cmake --build build
"./build/Release/linux x64/shellm" llama-cli -m model.gguf
```

### Windows (Visual Studio / MSVC)

```bat
cmake -B build
cmake --build build --config Release
"build\Release\win x64\shellm.exe" llama-cli -m model.gguf
```

`llama-cli` must be available in your system's `PATH`, or you must provide its full executable path.

### Testing without a model

On Linux/macOS, you can test Shellm using the included mock executable:

```sh
"./build/Release/linux x64/shellm" tests/fake-llama-cli.py
```

### Rendering a Markdown file

```sh
shellm --render answer.md
```

## Supported Markdown Elements

Shellm currently renders:

- Headings
- **Bold**, *italic*, and ~~strikethrough~~
- Inline code
- Links
- Ordered and unordered lists
- Nested lists and task lists
- Blockquotes
- Tables
- Horizontal rules
- Fenced code blocks

Responses are rendered progressively as they are generated, maintaining the interactive experience of the original terminal interface.

### Mathematical Expressions

Shellm supports rendering LaTeX-style mathematical expressions using Unicode characters.

Supported delimiters include:

- Inline: `$...$` and `\(...\)`
- Display: `$$...$$` and `\[...\]`

Mathematical expressions are approximated using Unicode text, including:

- Greek letters and mathematical symbols
- Superscripts and subscripts
- Roots and accents
- Stacked fractions
- Multi-line matrices, cases, and aligned equations

Where Unicode does not provide a suitable raised or lowered character, expressions fall back to textual representations such as `^(...)` or `_(...)`. Unsupported commands are displayed as written.

To see a sample:

```sh
"./build/Release/linux x64/shellm" --render tests/math.md
```

## Architecture and Internals

Shellm sits between `llama-cli` and your terminal. Its operation is divided into three main responsibilities.

### 1. Capturing the Output

Normally, communication between two programs can be handled using a pipe:

```sh
llama-cli | renderer
```

However, this approach does not work reliably with `llama-cli` on Linux and macOS because it writes its interactive chat output directly to `/dev/tty`, bypassing standard output redirection.

To overcome this, Shellm creates a **pseudo-terminal (PTY)**, essentially a virtual terminal with two ends.

`llama-cli` interacts with one end as though it were connected to a real terminal, while Shellm controls the other end and captures its output.

This is the same general technique used by tools such as SSH and tmux.

**Linux / macOS**

```text
Keyboard → Shellm → Pseudo-terminal → llama-cli
Screen   ← Shellm ← Pseudo-terminal ← llama-cli
```

**Windows**

```text
Keyboard ───────────────────────────→ llama-cli
Screen   ← Shellm ← Pipe ←────────── llama-cli
```

Windows follows a simpler approach because `llama-cli` writes its output to standard output, allowing Shellm to capture it through a regular pipe.

### 2. Identifying the LLM Response

Shellm needs to distinguish between user input, generated responses, and terminal metadata.

Simply looking for a prompt character such as `>` is unreliable because the generated Markdown itself may contain blockquotes or other text with the same character.

Instead, Shellm uses the ANSI escape sequences emitted by `llama-cli` to identify different sections of the output.

For example:

```text
ESC[32m  > what is a pointer?
ESC[0m   A **pointer** is ...
ESC[35m  [ Prompt: ... t/s ]
ESC[0m
ESC[32m  >
```

The colour sequences provide useful context:

| Sequence | Meaning | Shellm behaviour |
|---|---|---|
| `ESC[32m` | Green | User input; preserve as is |
| `ESC[0m` | Reset | Generated response; render as Markdown |
| `ESC[35m` | Magenta | Timing and prompt metadata; preserve as is |

This allows Shellm to identify the generated response without accidentally interpreting user input or terminal metadata as Markdown.

### 3. Rendering While Streaming

LLM responses arrive incrementally, often a few characters or tokens at a time.

This creates a challenge for Markdown rendering because formatting elements may not be complete when the renderer receives them.

For example, consider a response arriving in two parts:

```text
**imp
```

At this point, the bold formatting is incomplete. Rendering it immediately would expose the Markdown markers.

The next part arrives:

```text
ortant**
```

Now the complete Markdown element can be rendered correctly.

Shellm handles this by temporarily redrawing unfinished blocks:

1. New text is received and appended to the current block.
2. The current block is rendered.
3. If the block is still incomplete, the cursor moves back and the previous rendering is erased.
4. When additional text arrives, the block is rendered again.
5. Once a block is considered complete, it is printed permanently.

A blank line or closing code fence generally indicates that a block has finished.

This approach avoids redrawing the entire response every time new text arrives. That is important because terminal lines that have already scrolled off-screen cannot reliably be erased, which would otherwise result in duplicated output.

## Platform-Specific Behaviour

### Windows

- Requires Windows 10 or later.
- Windows Terminal is recommended.
- When output is piped, `llama-cli` uses basic line input, so Tab completion is unavailable.
- Shellm automatically adds `--color on` to the command, requiring a recent `llama.cpp` build.
- Text entered while a response is still streaming may be echoed out of place.

### Linux / macOS

- Uses a pseudo-terminal to capture interactive output.
- Colour output must remain enabled for Markdown rendering.
- Older `llama.cpp` builds may require explicitly passing `--color`.

## Limitations

- **Colour dependency:** Rendering depends on the ANSI colour sequences currently emitted by `llama-cli`. Disabling colour output prevents Shellm from identifying the response correctly.
- **Long blocks:** While a block is longer than the visible terminal area, only its tail is displayed until the block is completed.
- **Mathematical rendering:** Mathematical expressions are approximated using Unicode characters. Where Unicode has no suitable raised or lowered character, textual fallbacks are used. Unsupported LaTeX commands are displayed as written.
- **No syntax highlighting:** Code blocks are rendered, but programming-language syntax highlighting is not currently implemented.
- **Reasoning output:** Sections such as `[Start thinking]` are left as plain text.
- **Character widths:** Certain emoji and complex scripts have terminal-dependent display widths, which can misalign tables.
- **Terminal resizing:** Resizing the terminal during an answer stream may leave a few stray lines.
- **Piped input/output:** When input or output is already piped, Shellm runs the underlying command unchanged. On Linux/macOS, add `--simple-io --color off` to capture a `-st` answer using `>`, because `llama-cli` otherwise writes directly to the terminal.

## Future Improvements

Potential areas for future development include:

- Syntax highlighting for fenced code blocks.
- More accurate mathematical expression rendering.
- More robust response detection independent of `llama-cli` colour formatting.
- Improved terminal resizing and streaming behaviour.
- Broader support for terminal emulators and inference engines.

## License

Shellm is an open-source project distributed under the **MIT License**.

See [LICENSE](LICENSE) for details.
