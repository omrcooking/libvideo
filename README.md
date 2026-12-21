<div align="center">

<p align="center">
  <img src="docs/images/logo-mark.png" alt="vcli logo" width="108"/>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/title-dark.svg?v=2"/>
    <source media="(prefers-color-scheme: light)" srcset="docs/images/title-light.svg?v=2"/>
    <img src="docs/images/title-dark.svg?v=2" alt="vcli — libvideo" width="600"/>
  </picture>
</p>

A single C++20 & GPU binary that turns declarative `.lv` files into **144p → 8K, 1 → 1000 FPS** MP4 / WebM / MOV / GIF videos directly on the GPU — **no browser, no Node.js, no temp PNGs.**

[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)](CMakeLists.txt)
[![OpenGL](https://img.shields.io/badge/OpenGL-3.3_Core-5586A4?style=for-the-badge&logo=opengl&logoColor=white)](src/renderer.cpp)
[![Platforms](https://img.shields.io/badge/Windows%20%7C%20macOS%20%7C%20Linux-supported-10B981?style=for-the-badge)](#install)
[![License: MIT](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)
[![Created with AI](https://img.shields.io/badge/Created_with-AI-8B5CF6?style=for-the-badge&logo=sparkles&logoColor=white)](#)

[**Quick Start**](#-quick-start) · [**Gallery**](#-showcase) · [**Benchmarks**](#-real-world-benchmarks) · [**3D Models (.glb/.obj/.fbx)**](#-custom-3d-models-glb--gltf--obj--fbx) · [**AI Agent Guide**](docs/AI_GUIDE.md)

<br/>

<img src="docs/images/motorcycle-3d.png" alt="vcli 3D Motorcycle Sunset Render" width="880"/>

*Rendered in **1.85 seconds** (278 3D/2D elements, 180 frames, 1280×720 @ 30fps) on a single RTX 4060.*

</div>

---

## Our Goal

**Generate ultra-fast draft & pre-viz videos for generative AI video models (Seedance 2.6, Google Flow, and similar).**

Generating directly with heavy AI video models is slow and expensive when you are still blocking camera angles, timing, layouts, or motion. `vcli` lets AI agents sketch a clean 2D/3D draft in a `.lv` file and render it on the GPU in seconds — giving models like **Seedance 2.6** and **Google Flow** a fast, structured visual reference before final generation.

---

## ⚡ Why `vcli`?

Most programmatic video tools spin up a headless Chromium browser, render HTML/CSS on the CPU, screenshot hundreds of PNGs to disk, and stitch them together. That takes minutes for a 5-second clip.

**`vcli` takes a completely different path:**

- **Native C++20 + OpenGL 3.3 Core** — renders crisp SDF vectors, gradients, UTF-8 text, images, **and full 3D scenes** straight on your GPU.
- **Zero disk thrash** — offscreen FBO + double-buffered async PBO readback pipes raw frames directly into FFmpeg stdin.
- **144p to 8K, 1 to 1000 safe FPS** — switch resolution & frame rate from the CLI without rewriting coordinates. Automatically warns on `4K+` / `>60 FPS` heavy loads and clamps unsafe values (`>1000` for video, `>50` for GIF).
- **Multi-backend GPU engine** — `--backend auto|opengl|vulkan|metal|dx11|dx12`. **FIVE native backends**: **OpenGL 3.3 Core** (Windows/Linux/macOS), **Vulkan 1.2+ / SPIR-V** (Windows/Linux/macOS with Vulkan SDK), **Apple Metal** (macOS native MSL), **Direct3D 11**, and **Direct3D 12** (Windows native HLSL 5.0!).
- **Built for AI agents** — clean JSON-with-comments `.lv` format, built-in `vcli schema`, `vcli docs`, and machine-readable `vcli validate --json` diagnostics with fix hints.
- **Bring your own 3D assets** — native `.glb`, `.gltf`, `.obj`, and `.fbx` loading via embedded `cgltf` + `ufbx` (zero Assimp bloat).
- **One tiny, cross-platform binary** — compiles in seconds on **Windows, macOS, and Linux**.

---

## 📊 Real-World Benchmarks

Measured on `examples/demo.lv` (5 seconds, H.264 `libx264 -preset ultrafast`, NVIDIA GeForce RTX 4060):

| Preset | Resolution | FPS | Frames | Render Time | Throughput | Realtime Factor |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `144p` | `256×144` | `24` | `120` | **0.10 s** | **1,233.57 fps** | **51.4× faster** |
| `480p` | `854×480` | `30` | `150` | **0.34 s** | **442.43 fps** | **14.7× faster** |
| `720p` | `1280×720` | `120` | `600` | **1.82 s** | **329.63 fps** | **2.7× faster** |
| `1080p` | `1920×1080` | `60` | `300` | **2.06 s** | **145.54 fps** | **2.4× faster** |
| `2k` | `2560×1440` | `60` | `300` | **4.08 s** | **73.45 fps** | **1.2× faster** |
| `4k` | `3840×2160` | `30` | `150` | **4.50 s** | **33.36 fps** | **1.1× faster** |

> Need **8K (`7680×4320`)**, **90 FPS**, **240 FPS**, or custom **500 FPS** slow-mo? Just pass `--res 8k --fps 240`.

---

## 🎬 Showcase

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/images/demo-2d.png" alt="2D SDF Graphics & Turkish Unicode Text"/><br/>
      <sub><b>2D SDF UI & Unicode Text</b> — <code>examples/demo.lv</code> (0.54s @ 720p)</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/images/demo-3d.png" alt="3D Studio Lighting Primitives"/><br/>
      <sub><b>3D Studio Lighting & Wireframe</b> — <code>examples/demo3d.lv</code> (0.52s @ 720p)</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/images/models-obj-glb-fbx.png" alt="Custom OBJ GLB FBX Model Loading"/><br/>
      <sub><b>Native .OBJ / .GLB / .FBX Import</b> — 0.25s @ 720p</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/images/motorcycle-3d.png" alt="3D Motorcycle Sunset Scene"/><br/>
      <sub><b>278-Element 3D Scene + 2D HUD</b> — <code>examples/motorcycle.lv</code> (1.85s)</sub>
    </td>
  </tr>
</table>

---

## 🚀 Quick Start

```bash
# 1. Scaffold a starter project (presets: hello, shorts, 3d)
vcli init draft.lv --preset 3d

# 2. Validate with AI-friendly JSON diagnostics
vcli validate draft.lv --json

# 3. Render blazingly fast at any resolution & FPS
vcli build draft.lv -o draft.mp4 --res 480p --fps 24     # instant draft
vcli build draft.lv -o video.mp4 --res 1080p --fps 60    # full HD 60fps
vcli build draft.lv -o ultra.mp4 --res 4k --fps 60       # 4K 60fps
vcli build draft.lv -o master.mp4 --res 8k --fps 30      # 8K master
vcli build draft.lv -o slowmo.mp4 --res 720p --fps 120   # 120fps smooth
vcli build draft.lv -o clip.webm --res 720p --fps 30     # WebM (VP9)
vcli build draft.lv -o loop.gif --res 480p --fps 15      # GIF

# 4. Open interactive real-time OpenGL preview
vcli preview draft.lv
# Controls: Space (pause) | Left/Right (scrub) | R (restart) | Esc (quit)
```

---

## 📦 Install

### Prerequisites
- CMake 3.16+ and a C++20 compiler (GCC, Clang, or MSVC)
- `ffmpeg` in `PATH` (for encoding & audio muxing)

<details>
<summary><b>Linux (Ubuntu / Debian)</b></summary>

```bash
sudo apt-get install -y build-essential cmake libgl1-mesa-dev libx11-dev \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev ffmpeg
```
</details>

<details>
<summary><b>macOS</b></summary>

```bash
brew install cmake ffmpeg
```
</details>

<details>
<summary><b>Windows</b></summary>

Works out of the box with MinGW-w64 or MSVC. Install FFmpeg via `winget install Gyan.FFmpeg`.
</details>

### Build from source

```bash
git clone https://github.com/omrcooking/libvideo.git
cd libvideo
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

The binary is output to `build/vcli` (or `build/vcli.exe` / `build/Release/vcli.exe` on Windows).

> **Headless Linux servers:** prefix with `xvfb-run -a ./build/vcli build ...`

---

## 🧊 Custom 3D Models (`.glb` / `.gltf` / `.obj` / `.fbx`)

Drop any Blender, Sketchfab, or generated 3D model straight into your `.lv` file:

```json
{
  "title": "Product Showcase",
  "width": 1920,
  "height": 1080,
  "fps": 60,
  "duration": 5.0,
  "background": "#070B14",
  "camera": {
    "pos": [0, 1.8, 6.0],
    "target": [0, 0.5, 0],
    "fov": 45
  },
  "elements": [
    {
      "type": "model",
      "src": "models/product.glb",
      "pos": [0, 0, 0],
      "scale3": [1, 1, 1],
      "color": "#38BDF8",
      "metallic": 0.75,
      "roughness": 0.22,
      "keyframes": [
        { "t": 0.0, "rot": [0, 0, 0] },
        { "t": 5.0, "rot": [0, 360, 0], "easing": "linear" }
      ]
    },
    {
      "type": "text",
      "anchor": "bottom-center",
      "x": 960,
      "y": 980,
      "text": "Built with vcli",
      "font_size": 52,
      "color": "#F8FAFC"
    }
  ]
}
```

---

## 🤖 Built for AI Agents

Give any LLM `vcli docs` (or [docs/AI_GUIDE.md](docs/AI_GUIDE.md)) and [docs/schema.json](docs/schema.json).

```text
AI writes video.lv
   └─▶ vcli validate video.lv --json     (exact error paths + fix suggestions)
         └─▶ vcli build video.lv --res 480p --fps 24 --json   (0.3s draft check)
               └─▶ vcli build video.lv --res 4k --fps 60 --json   (final master)
```

### Supported CLI Commands

| Command | Description |
| :--- | :--- |
| `vcli build <file.lv> [opts]` | Render `.lv` to MP4 / WebM / MOV / GIF |
| `vcli preview <file.lv>` | Live interactive OpenGL preview window |
| `vcli validate <file.lv> [--json]` | Validate syntax, schema, and asset paths |
| `vcli info <file.lv> [--json]` | Show resolution, FPS, duration, frames, and elements |
| `vcli init [file.lv] [--preset P]` | Scaffold starter file (`hello`, `shorts`, `3d`) |
| `vcli schema` | Print full JSON Schema for `.lv` |
| `vcli docs` | Print concise AI quick-reference guide |
| `vcli backends` | List detected graphics APIs (`opengl`, `vulkan`, `dx11`, `dx12`) |
| `vcli version` | Print version and detected FFmpeg encoder |

### Resolution, FPS & Backend Options

- **`--res` / `--quality`:** `8k` (`7680×4320`), `4k` (`3840×2160`), `2k`/`1440p` (`2560×1440`), `1080p` (`1920×1080`), `720p` (`1280×720`), `480p` (`854×480`), `240p` (`426×240`), `144p` (`256×144`), or any custom `WxH` (e.g. `1080x1920`).
- **`--fps`:** Safe playable range **`1..1000`** for MP4/WebM/MOV (warns `>60` for render time/size and `>240` for player compatibility; GIF safely clamped to **`50`** FPS).
- **`--backend`:** `auto`, `opengl` (native, all platforms), `vulkan` (native SPIR-V, Windows/Linux/macOS with Vulkan SDK), `metal` (native MSL, macOS), `dx11` (native HLSL 5.0, Windows), `dx12` (native HLSL 5.0, Windows).
- **`--hwaccel`:** `auto`, `none`, `nvenc`, `qsv`, `amf`, `videotoolbox`.
- **`--scale`:** Multiplier (e.g. `--scale 0.5` for instant drafts).
- **`--preview`:** Show live OpenGL window while rendering.
- **`--json`:** Machine-readable build metrics for AI agents and CI pipelines.

---

## ✂️ Companion Tool: `vcutter`

<img src="docs/images/vcutter-logo-mark.png" alt="vcutter logo" width="64" align="left" hspace="12"/>

`vcutter` is built alongside `vcli` and turns any video into a clean **AI / `vcli`-ready `.zip` bundle** by finding the middle frame of the highest-motion moment in every second window.

<br clear="left"/>

```bash
vcutter input.mp4 -o pack.zip [--every-sec 1.0] [--photos extra_imgs/] [--json]
```

Output `.zip` layout:
```text
pack.zip
├── content.json        # metadata, frame timestamps & motion scores
├── transpile.json      # vcli-ready (.lv) draft skeleton referencing frame_<n>.png
├── frame_0.png ...     # middle frame of the highest-change moment per window
├── voice.mp3           # extracted audio track (if present in source video)
└── contentphotos/      # optional extra PNG/JPG images (--photos)
```

---

## Architecture

- **Vendored single-file dependencies** (fast, reliable builds): `nlohmann/json`, `stb_image`, `stb_truetype`, `cgltf`, `ufbx`
- **Fetched automatically via CMake:** GLFW 3.4
- **Self-contained OpenGL 3.3 Core loader:** zero external GLAD setup
- **Full UTF-8 / Unicode text atlas:** automatic system font discovery on Windows, macOS, and Linux

---

## License

[MIT](LICENSE) — free for personal, open-source, and commercial use.

<div align="center">

**If `vcli` saves you render time, please consider giving it a ⭐!**

</div>
