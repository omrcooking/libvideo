# libvideo (`vcli`)

**AI-first, ultra-fast 2D & 3D draft video compiler powered by C++20 and OpenGL 3.3 Core.**

AIs describe video content, coordinates, text, images, shapes, **3D objects, cameras, lights**, keyframes, and audio in a clean `.lv` file (JSON with optional comments). `vcli` renders it directly on the GPU via OpenGL offscreen FBOs + depth buffer + double-buffered PBO async readback and streams raw frames into FFmpeg for fast MP4 / WebM / MOV / GIF export — or opens a real-time OpenGL preview window.

---

## Features

- **Blazing fast GPU pipeline**: OpenGL 3.3 Core SDF shaders (razor-sharp rounded rectangles, circles, borders, linear gradients, anti-aliased UTF-8 text, rounded images), **3D studio lighting renderer** (`box`, `sphere`, `cylinder`, `cone`, `torus`, `plane`, and custom **`.glb` / `.gltf` / `.obj` / `.fbx`** 3D models via `cgltf` + `ufbx`, animated camera & lights, wireframe mode), offscreen FBO with depth buffer and flipped-Y ortho/perspective projection (zero CPU row flip), double-buffered PBO async readback piped straight to FFmpeg.
- **Multi-format export**: `mp4` (H.264), `webm` (VP9), `mov`, `gif`, plus optional hardware encoder flags (`--hwaccel nvenc|qsv|amf|videotoolbox`).
- **Built-in audio mixing**: Multiple audio tracks with `start`, `volume`, `fade_in`, `fade_out`, `trim_start`, `trim_end` muxed in one pass.
- **Unicode / Turkish text out of the box**: Embedded `stb_truetype` UTF-8 dynamic glyph atlas with automatic system font discovery (supports `ğüşöçıİĞÜŞÖÇ` and custom `.ttf`/`.otf` fonts).
- **Live OpenGL preview**: `vcli preview <file>.lv` or `vcli build <file>.lv --preview` (Space to pause, Left/Right to scrub, R to restart, Esc to quit).
- **Designed for AI agents**:
  - `vcli schema` — full JSON Schema
  - `vcli docs` — concise LLM-ready cheat sheet
  - `vcli validate <file.lv> --json` — structured diagnostics with `path`, `message`, `severity`, and `suggestion`
  - `vcli init [file.lv] [--preset hello|shorts|3d]` — instant starter templates
  - Optional sequential `scenes[]` array so AIs don't have to calculate cumulative timestamps manually.
- **Cross-platform**: Builds cleanly on **Windows, Linux, and macOS** via CMake.

---

## Prerequisites

- CMake 3.16+ and a C++20 compiler (GCC, Clang, or MSVC)
- **FFmpeg** in `PATH`
- Platform OpenGL/window libs:
  - **Windows**: Built-in (MinGW-w64 or MSVC)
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

The compiled executable is `build/vcli` (or `build/vcli.exe` / `build/Release/vcli.exe` on Windows).

---

## Quick Start

```bash
# Scaffold a starter .lv project (hello, shorts, or 3d)
vcli init draft.lv --preset 3d

# Validate with machine-readable JSON diagnostics
vcli validate draft.lv --json

# Fast GPU render to MP4 (2D & 3D)
vcli build examples/demo.lv -o demo.mp4
vcli build examples/demo3d.lv -o demo3d.mp4

# Ultra-fast half-res draft render
vcli build examples/demo3d.lv -o draft.mp4 --scale 0.5 --fps 24

# Export WebM or GIF
vcli build examples/demo.lv -o demo.webm
vcli build examples/demo.lv -o demo.gif --scale 0.5 --fps 15

# Render with live OpenGL preview window
vcli build examples/demo3d.lv -o demo3d.mp4 --preview

# Interactive preview only (no export)
vcli preview examples/demo3d.lv
```

## CLI Commands

| Command | Description |
| --- | --- |
| `vcli build <file.lv> [opts]` | Render `.lv` to MP4 / WebM / MOV / GIF (and optionally `--preview`) |
| `vcli preview <file.lv>` | Open real-time OpenGL preview window |
| `vcli validate <file.lv> [--json]` | Validate `.lv` syntax, schema, and asset paths |
| `vcli info <file.lv> [--json]` | Print resolution, FPS, duration, frame count, and elements |
| `vcli init [file.lv] [--preset P]` | Create starter `.lv` file (`hello`, `shorts`, `3d`) |
| `vcli schema` | Print full JSON Schema for `.lv` files |
| `vcli docs` | Print concise AI quick-reference guide |
| `vcli version` | Print version and detected FFmpeg encoder |

## For AI Agents

Give your LLM the output of `vcli docs` (or [docs/AI_GUIDE.md](docs/AI_GUIDE.md)) and [docs/schema.json](docs/schema.json).

## Headless Linux Rendering

```bash
xvfb-run -a ./build/vcli build examples/demo3d.lv -o demo3d.mp4
```

## License

MIT — see [LICENSE](LICENSE).
