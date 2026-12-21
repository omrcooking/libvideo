# libvideo (`lvc`)

**AI-first, ultra-fast draft video compiler powered by C++20 and OpenGL 3.3 Core.**

AIs describe video content, coordinates, text, images, shapes, keyframes, and audio in a clean `.lv` file (JSON with optional comments). `lvc` renders it directly on the GPU via OpenGL offscreen FBOs + double-buffered PBO async readback and streams raw frames into FFmpeg for fast MP4 / WebM / MOV / GIF export — or opens a real-time OpenGL preview window.

---

## Features

- **Blazing fast GPU pipeline**: OpenGL 3.3 Core SDF shaders (razor-sharp rounded rectangles, circles, borders, linear gradients, anti-aliased UTF-8 text, rounded images), offscreen FBO with flipped-Y ortho projection (zero CPU row flip), double-buffered PBO async readback piped straight to FFmpeg (zero temp PNG files on disk).
- **Multi-format export**: `mp4` (H.264), `webm` (VP9), `mov`, `gif`, plus optional hardware encoder flags (`--hwaccel nvenc|qsv|amf|videotoolbox`).
- **Built-in audio mixing**: Multiple audio tracks with `start`, `volume`, `fade_in`, `fade_out`, `trim_start`, `trim_end` muxed in one pass.
- **Unicode / Turkish text out of the box**: Embedded `stb_truetype` UTF-8 dynamic glyph atlas with automatic system font discovery (supports `ğüşöçıİĞÜŞÖÇ` and custom `.ttf`/`.otf` fonts).
- **Live OpenGL preview**: `lvc preview <file>.lv` or `lvc build <file>.lv --preview` (Space to pause, Left/Right to scrub, R to restart, Esc to quit).
- **Designed for AI agents**:
  - `lvc schema` — full JSON Schema
  - `lvc docs` — concise LLM-ready cheat sheet
  - `lvc validate <file.lv> --json` — structured diagnostics with `path`, `message`, `severity`, and `suggestion`
  - `lvc init [file.lv] [--preset hello|shorts]` — instant starter templates
  - Optional sequential `scenes[]` array so AIs don't have to calculate cumulative timestamps manually.
- **Cross-platform**: Builds cleanly on **Windows, Linux, and macOS** via CMake. Minimal dependencies (`nlohmann/json`, `stb_image`, `stb_truetype` vendored in `third_party/`, GLFW 3.4 fetched by CMake, self-contained OpenGL 3.3 loader).

---

## Prerequisites

- CMake 3.16+ and a C++20 compiler (GCC, Clang, or MSVC)
- **FFmpeg** in `PATH` (for MP4/WebM/MOV/GIF encoding and audio muxing)
- Platform OpenGL/window libs:
  - **Windows**: Built-in (works with MinGW-w64 or MSVC)
  - **macOS**: Xcode Command Line Tools (`brew install cmake ffmpeg`)
  - **Linux (Ubuntu/Debian)**:
    ```bash
    sudo apt-get install -y build-essential cmake libgl1-mesa-dev libx11-dev \
      libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev ffmpeg
    ```

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The compiled executable is `build/lvc` (or `build/lvc.exe` / `build/Release/lvc.exe` on Windows).

---

## Quick Start

```bash
# Scaffold a starter .lv project
lvc init draft.lv

# Validate with machine-readable JSON diagnostics
lvc validate draft.lv --json

# Fast GPU render to MP4
lvc build examples/demo.lv -o demo.mp4

# Ultra-fast half-res draft render
lvc build examples/demo.lv -o draft.mp4 --scale 0.5 --fps 24

# Export WebM or GIF
lvc build examples/demo.lv -o demo.webm
lvc build examples/demo.lv -o demo.gif --scale 0.5 --fps 15

# Render with live OpenGL preview window
lvc build examples/demo.lv -o demo.mp4 --preview

# Interactive preview only (no export)
lvc preview examples/demo.lv
```

## For AI Agents

Give your LLM the output of `lvc docs` (or [docs/AI_GUIDE.md](docs/AI_GUIDE.md)) and [docs/schema.json](docs/schema.json).

Recommended loop:
1. Write a `.lv` file with pixel coordinates (`(0, 0)` top-left).
2. Run `lvc validate draft.lv --json` and fix any reported issues using the `suggestion` hints.
3. Run `lvc build draft.lv -o out.mp4 --json` and inspect `ok`, `elapsed_sec`, and `render_fps`.

## CLI Commands

| Command | Description |
| --- | --- |
| `lvc build <file.lv> [opts]` | Render `.lv` to MP4 / WebM / MOV / GIF (and optionally `--preview`) |
| `lvc preview <file.lv>` | Open real-time OpenGL preview window |
| `lvc validate <file.lv> [--json]` | Validate `.lv` syntax, schema, and asset paths |
| `lvc info <file.lv> [--json]` | Print resolution, FPS, duration, frame count, and elements |
| `lvc init [file.lv] [--preset P]` | Create starter `.lv` file (`hello`, `shorts`) |
| `lvc schema` | Print full JSON Schema for `.lv` files |
| `lvc docs` | Print concise AI quick-reference guide |
| `lvc version` | Print version and detected FFmpeg encoder |

### Build Options

- `-o, --output <path>` — output file path
- `--format mp4|webm|mov|gif` — force output container format
- `--fps <N>` — override FPS from `.lv`
- `--scale <F>` — resolution scale multiplier (e.g. `0.5` for fast drafts)
- `--preview` — show live OpenGL window while rendering
- `--no-render` — open preview only, skip file export
- `--hwaccel auto|none|nvenc|qsv|amf|videotoolbox` — encoder selection
- `--preset <p>` — x264 speed preset (default: `ultrafast`)
- `--crf <N>` — quality factor (default: `23`)
- `--json` — machine-readable JSON output

## Headless Linux Rendering

On Linux servers without a physical display, run with `xvfb-run`:

```bash
xvfb-run -a ./build/lvc build examples/demo.lv -o demo.mp4
```

## License

MIT — see [LICENSE](LICENSE).
