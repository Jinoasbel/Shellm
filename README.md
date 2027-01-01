<!-- <h1 align="center">shellm</h1>

<h2 align="center" style="word-spacing: 5px; letter-spacing: 5px">Shell + LLM</h2>

<h3 align="center"><i>Render Markdown directly in your terminal while interacting with local LLMs.</i></h3>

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

**Shellm addresses this gap by rendering Markdown directly inside the terminal as the LLM generates its response.**

## Features

- **Live Markdown Rendering:** Renders LLM responses progressively, on every turn of an interactive conversation.
- **Mathematical Expressions:** Supports LaTeX-style expressions with Unicode-based rendering.
- **Persistent Settings:** Saves runtime and display preferences between sessions.
- **Thinking Visibility:** Choose between displaying reasoning output and a loading spinner.
- **Standalone Markdown Rendering:** Render existing `.md` files directly.
- **Cross-Platform:** Supports Windows, Linux and macOS.

<p align="center">
  <img src="res/SC1.png" style="width: 85%">
</p>

<p align="center"><img src="res/SC2.png" style="width: 85%"></p>

## Usage

Shellm acts as a wrapper around `llama-cli`, intercepting its output and rendering Markdown directly in the terminal.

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

### Settings

Settings are saved persistently, so each preference only needs to be configured once.

```sh
shellm --def_llm_runtime llama-cli
```

After configuring the runtime, you can launch it directly:

```sh
shellm -m model.gguf [llama-cli flags]
```

Control the visibility of thinking output:

```sh
shellm --show_thinking f
```

- `f` or `false`: Display a spinner instead of reasoning output.
- `t` or `true`: Display thinking output.

View the current configuration:

```sh
shellm --config
```

Settings are stored in:

- **Windows:** `%APPDATA%\shellm\config.bin`
- **Linux/macOS:** `~/.config/shellm/config.bin`

Set the `SHELLM_CONFIG` environment variable to use a different configuration file.

The configuration file uses a compact binary format:

```text
SHLM | Format version | Setting records
```

Each record contains a one-byte tag, a two-byte little-endian length, and its value.

| Tag | Setting |
|---|---|
| 1 | LLM runtime |
| 2 | Show thinking |

Unknown tags are skipped when reading the configuration, allowing forward compatibility.

### Chat Commands

Shellm supports commands during an interactive session.

| Command | Behaviour |
|---|---|
| `/cls` | Clears the screen and terminal scrollback without clearing the conversation history. |

To clear the actual conversation history, use `llama-cli`'s own `/clear` command.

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

### Testing Without a Model

On Linux/macOS, you can test Shellm using the included mock executable:

```sh
"./build/Release/linux x64/shellm" tests/fake-llama-cli.py
```

### Rendering a Markdown File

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

| Type | Delimiters |
|---|---|
| Inline | `$...$` and `\(...\)` |
| Display | `$$...$$` and `\[...\]` |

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
Keyboard → Shellm → llama-cli
Screen   ← Shellm ← Pipe ← llama-cli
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
- Shellm reads user input and passes it to `llama-cli` one line at a time.

### Linux / macOS

- Uses a pseudo-terminal to capture interactive output.
- Colour output must remain enabled for Markdown rendering.
- Older `llama.cpp` builds may require explicitly passing `--color`.

## Limitations

- **Colour dependency:** Rendering depends on the ANSI colour sequences currently emitted by `llama-cli`. Disabling colour output prevents Shellm from identifying the response correctly.
- **Long blocks:** While a block is longer than the visible terminal area, only its tail is displayed until the block is completed.
- **Mathematical rendering:** Mathematical expressions are approximated using Unicode characters. Where Unicode has no suitable raised or lowered character, textual fallbacks such as `^(...)` and `_(...)` are used. Unsupported LaTeX commands are displayed as written.
- **No syntax highlighting:** Code blocks are rendered, but programming-language syntax highlighting is not currently implemented.
- **Thinking output:** `--show_thinking f` hides content marked by `llama-cli` as `[Start thinking]`. Reasoning written as ordinary text by a model cannot be detected automatically.
- **Character widths:** Table borders are positioned by column, preventing emoji widths from shifting the borders. However, text inside cells may still appear slightly misaligned depending on how the terminal renders emoji and complex scripts.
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

See [LICENSE](LICENSE) for details. -->


<h1 align="center">shellm</h1>

<h2 align="center">Shell + LLM</h2>
<h4 align="center">V0.4.0</h4>

<h3 align="center"><i>Render Markdown directly in your terminal while interacting with local LLMs.</i></h3>

---

<p align="left">
  <img src="https://img.shields.io/badge/Shellm-9a1ec7">
  <img src="https://img.shields.io/badge/C%2B%2B-17-blue">
  <img src="https://img.shields.io/badge/license-MIT-green">
  <img src="https://img.shields.io/badge/Windows%20%7C%20Linux%20%7C%20macOS-126967">
</p>

<p align="center"><img src="res/shellm.png" width=90%></p>

https://github.com/user-attachments/assets/4b2d9f64-619f-46fa-b35c-e03ce37a7ebe

## The Problem

Local LLMs have become increasingly capable, and inference engines such as [llama.cpp](https://github.com/ggml-org/llama.cpp) make running them locally more accessible than ever, with relatively low system resource requirements.

However, there is a usability problem: LLMs predominantly generate structured responses in Markdown. Traditional terminals do not natively render Markdown, meaning headings, tables, code blocks, lists, and other formatting elements appear as raw text.

Existing Markdown viewers generally require saving responses as `.md` files before rendering them. This becomes particularly inconvenient during interactive conversations, where responses are generated continuously rather than stored as individual files.

**Shellm addresses this gap by rendering Markdown directly inside the terminal as the LLM generates its response.**

## Features

- **Live Markdown Rendering:** Renders LLM responses progressively, on every turn of an interactive conversation.
- **Mathematical Expressions:** Supports LaTeX-style expressions with Unicode-based rendering.

<p align="center"><img src="res/symbols.png" width=90%></p>


- **Persistent Settings:** Saves runtime, display, and colour preferences between sessions.
- **Customisable Colours:** Configure colours for headings, paragraphs, code, links, lists, quotes, and tables.

<p align="center"><img src="res/colors.png" width=90%></p>

- **Thinking Visibility:** Choose between displaying reasoning output and a loading spinner.
- **Runtime Metrics:** Toggle inference performance information.
- **Emoji Control:** Enable or disable emojis while preserving their meaningful symbols.
- **Standalone Markdown Rendering:** Render existing `.md` files directly.
- **Optimised Rendering:** Redraws only changed terminal lines at a capped refresh rate.
- **Cross-Platform:** Supports Windows, Linux and macOS.

<p align="center"><img src="res/table.png" width=90%></p>


## Usage

Shellm acts as a wrapper around `llama-cli`, intercepting its output and rendering Markdown directly in the terminal.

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

### Settings

Settings are saved persistently, so each preference only needs to be configured once.

**Runtime configuration**

```sh
shellm --def_llm_runtime llama-cli
```

After configuring the runtime, you can launch it directly:

```sh
shellm -m model.gguf [llama-cli flags]
```

**Display preferences**

```sh
shellm --show_thinking f
shellm --show_emoji f
shellm --show_runtime_metrics f
```

- `--show_thinking`: Display reasoning output or show a spinner instead.
- `--show_emoji`: Enable or disable emojis in answers.
- `--show_runtime_metrics`: Toggle inference performance information.

Switches accept `t`, `true`, `f` or `false`.

When emojis are disabled, meaningful emojis are converted into plain symbols (for example, ✅ becomes ✓ and ❌ becomes ✗). Code blocks are not modified.

**Colour customisation**

```sh
shellm --ch1 ff8800 --cp silver
shellm --ccode 0ff --cpre default
```

Colour settings are named after HTML tags:

| Option | Element |
|---|---|
| `--ch1` to `--ch6` | Heading levels |
| `--cp` | Paragraph |
| `--cb` | Bold |
| `--ci` | Italic |
| `--ccode` | Inline code |
| `--cpre` | Code blocks |
| `--ca` | Links |
| `--cli` | List markers |
| `--cquote` | Blockquotes |
| `--ctable` | Tables |

A colour can be specified using:

- A named colour.
- A hexadecimal value (`f80`, `ff8800`).
- `default` to restore the terminal's default colour.

**PowerShell examples**

```powershell
shellm --show_emoji f --show_runtime_metrics f
shellm --ch1 ff8800 --cp silver --ccode 0ff
shellm --show_colors          # every named colour, shown in itself
shellm --show_colors 000      # preview a hex value
```

In PowerShell, leave out the `#` in hexadecimal colours or quote it (for example, `"#ff8800"`), because a bare `#` starts a comment.

**Inspecting settings**

```sh
shellm --show_colors
shellm --config
```

`--show_colors` lists available named colours, while providing a hexadecimal value previews that colour.

`--config` prints the current settings and the location of the configuration file.

Settings may be specified before or after `llama-cli` flags.

### Configuration Storage

Settings are stored persistently in:

- **Windows:** `%APPDATA%\shellm\config.bin`
- **Linux/macOS:** `~/.config/shellm/config.bin`

Set the `SHELLM_CONFIG` environment variable to use a different configuration file.

The configuration file uses a compact binary format:

```text
SHLM | Format version | Setting records
```

Each record contains:

1. A one-byte tag.
2. A two-byte little-endian length.
3. The setting value.

| Tag | Setting |
|---|---|
| 1 | LLM runtime |
| 2 | Show thinking |
| 3 | Show emoji |
| 4 | Show runtime metrics |
| 16 and above | Colour settings (RGB) |

Unknown tags are skipped when reading the configuration, allowing forward compatibility.

Existing configuration files remain compatible with v0.4.0.

### Chat Commands

Shellm supports commands during an interactive session.

| Command | Behaviour |
|---|---|
| `/cls` | Clears the screen and terminal scrollback without clearing conversation history. |

To clear the actual conversation history, use `llama-cli`'s own `/clear` command.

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

### Testing Without a Model

On Linux/macOS, you can test Shellm using the included mock executable:

```sh
"./build/Release/linux x64/shellm" tests/fake-llama-cli.py
```

### Rendering a Markdown File

```sh
shellm --render answer.md
```

## Performance Improvements (v0.4.0)

Version 0.4.0 introduces significant rendering optimisations and build improvements.

Previously, Shellm repeatedly redrew entire blocks while responses were streaming. This resulted in unnecessary terminal output and CPU usage.

The updated implementation:

- Redraws only changed lines instead of repeatedly refreshing entire blocks.
- Caps the redraw rate to reduce unnecessary terminal updates.
- Uses link-time optimisation (LTO) during compilation.
- Reduces executable size while improving rendering efficiency.

### Benchmark Comparison

Measured on Linux unless otherwise noted.

| Metric | v0.3.1 | v0.4.0 | Improvement |
|---|---:|---:|---:|
| CPU time (long streamed answer) | 0.40 s | 0.05 s | 87.5% less |
| Data sent to terminal | 4.15 MB | 0.15 MB | 96.4% less |
| Binary size | 343 KB | 252 KB | 26.5% smaller |
| Static Windows binary (MinGW) | 3.15 MB | 1.24 MB | 60.6% smaller |

### Graphical Performance Comparison

The following charts compare the measured values between v0.3.1 and v0.4.0. Each metric is independently scaled.

<p align="center"><img src="res/benchmark_summary.png" width=90% ></p>

The performance measurements demonstrate a substantial reduction in terminal I/O and CPU consumption, alongside smaller executable sizes.

**Note:** Performance was tested using `llama-cli` on Linux and MinGW builds under Wine. MSVC compilation has not yet been tested, so its performance and binary size remain unmeasured.

### Updating to v0.4.0

To update an existing project, replace your `src` folder and `CMakeLists.txt`, then rebuild:

```sh
cmake --build build --config Release --clean-first
```

For Linux/macOS builds:

```sh
cmake --build build --clean-first
```

If compilation with MSVC reports an error, provide the build output for troubleshooting.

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

| Type | Delimiters |
|---|---|
| Inline | `$...$` and `\(...\)` |
| Display | `$$...$$` and `\[...\]` |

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
Keyboard → Shellm → llama-cli
Screen   ← Shellm ← Pipe ← llama-cli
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

**v0.4.0 rendering optimisation:** Instead of repeatedly redrawing the entire response, Shellm now redraws only changed lines at a capped refresh rate. This reduces unnecessary terminal output and CPU consumption.

## Platform-Specific Behaviour

### Windows

- Requires Windows 10 or later.
- Windows Terminal is recommended.
- When output is piped, `llama-cli` uses basic line input, so Tab completion is unavailable.
- Shellm automatically adds `--color on` to the command, requiring a recent `llama.cpp` build.
- Shellm reads user input and passes it to `llama-cli` one line at a time.
- The trailing `\` is now removed from the screen after pressing Enter.

### Linux / macOS

- Uses a pseudo-terminal to capture interactive output.
- Colour output must remain enabled for Markdown rendering.
- Older `llama.cpp` builds may require explicitly passing `--color`.

## Limitations

- **Colour dependency:** Rendering depends on the ANSI colour sequences currently emitted by `llama-cli`. Disabling colour output prevents Shellm from identifying the response correctly.
- **Long blocks:** While a block is longer than the visible terminal area, only its tail is displayed until the block is completed.
- **Mathematical rendering:** Mathematical expressions are approximated using Unicode characters. Where Unicode has no suitable raised or lowered character, textual fallbacks such as `^(...)` and `_(...)` are used. Unsupported LaTeX commands are displayed as written.
- **No syntax highlighting:** Code blocks are rendered, but programming-language syntax highlighting is not currently implemented.
- **Thinking output:** `--show_thinking f` hides content marked by `llama-cli` as `[Start thinking]`. Reasoning written as ordinary text by a model cannot be detected automatically.
- **Character widths:** Table borders are positioned by column, preventing emoji widths from shifting the borders. However, text inside cells may still appear slightly misaligned depending on how the terminal renders emoji and complex scripts.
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