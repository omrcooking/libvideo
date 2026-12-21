# AI Authoring Guide for `libvideo` (`.lv` format)

Use this guide whenever generating or editing `.lv` video files for `vcli`.

## 1. Core Concepts

- A `.lv` file is **JSON** (line comments `//` and block comments `/* */` are allowed).
- **Coordinate system**: `(0, 0)` is the **top-left** corner; `(width, height)` is the **bottom-right** corner.
- **Time**: seconds as floating-point numbers (`0.0`, `1.5`, `3.25`).
- **Colors**: hex strings `#RGB`, `#RRGGBB`, or `#RRGGBBAA` (e.g. `"#38BDF8"`, `"#0F172AE6"`).
- **Paths**: image, font, and audio paths are resolved relative to the `.lv` file's directory.

## 2. Top-Level Structure

```json
{
  "title": "My Video",
  "width": 1280,
  "height": 720,
  "fps": 30,
  "duration": 5.0,
  "background": "#0B1020",
  "background2": "#182442",
  "background_angle": 135,
  "font": "optional/custom.ttf",
  "elements": [ ... ],
  "scenes": [ ... ],
  "audio": [ ... ]
}
```

Use either flat `elements[]` (absolute `start`/`end`) **or** sequential `scenes[]` (each with `duration`, auto-calculating `start`/`end`). You can even combine both.

## 3. Element Types

| `type` | Required / Key Fields |
| --- | --- |
| `rect` | `x`, `y`, `w`, `h`, `color`, optional `color2`, `gradient_angle`, `radius`, `stroke_width`, `stroke_color` |
| `rounded_rect` | Same as `rect` (use `radius` for corner rounding, e.g. `24`) |
| `circle` | `x`, `y`, `r`, `color`, optional `color2`, `stroke_width`, `stroke_color` |
| `line` | `x`, `y`, `x2`, `y2`, `stroke_width`, `color` |
| `text` | `x`, `y`, `text` (UTF-8, `\n` supported), `font_size`, `color`, optional `align` (`left`\|`center`\|`right`), `max_width`, `line_height`, `font` |
| `image` | `x`, `y`, `w`, `h`, `src`, optional `fit` (`cover`\|`contain`\|`stretch`), `radius` |

### Common Properties

- `id`: optional name for clarity
- `start`, `end` (or `duration`): visibility window in seconds
- `z`: draw order (higher draws on top)
- `anchor`: `top-left` (default), `top-center`, `top-right`, `center-left`, `center`, `center-right`, `bottom-left`, `bottom-center`, `bottom-right`
- `opacity`: `0.0` to `1.0`
- `rotation`: degrees clockwise
- `scale`: uniform multiplier

## 4. Keyframes & Easing

Animate any numeric property (`x`, `y`, `x2`, `y2`, `w`, `h`, `r`, `radius`, `stroke_width`, `opacity`, `rotation`, `scale`, `font_size`) or color (`color`, `color2`):

```json
"keyframes": [
  { "t": 0.0, "y": 420, "opacity": 0.0, "scale": 0.9 },
  { "t": 0.6, "y": 360, "opacity": 1.0, "scale": 1.0, "easing": "ease_out_back" },
  { "t": 4.4, "opacity": 1.0 },
  { "t": 5.0, "opacity": 0.0, "easing": "ease_in" }
]
```

Easings: `linear`, `ease_in`, `ease_out`, `ease_in_out`, `ease_out_back`, `ease_out_bounce`, `step`.

Set `"relative_keyframes": true` if `t` should be measured from the element's `start` time instead of video start.

## 5. Audio Tracks

```json
"audio": [
  {
    "src": "music.mp3",
    "start": 0.0,
    "volume": 0.6,
    "fade_in": 0.5,
    "fade_out": 1.0,
    "trim_start": 0.0,
    "trim_end": 10.0
  }
]
```

## 6. 3D Scenes, Camera & Lights

Right-handed world coordinates: `(0, 0, 0)` center, `+X` right, `+Y` up, `+Z` toward viewer.

- **3D element types:** `box` (`cube`), `sphere`, `cylinder`, `cone`, `torus`, `plane`, `mesh`/`model` (`.glb`, `.gltf`, `.obj`, `.fbx` via `src`).
- **Properties:** `pos: [x,y,z]`, `rot: [rx,ry,rz]` (degrees), `scale3: [sx,sy,sz]`, `size: [w,h,d]`, `r`, `h`, `d`, `tube`, `segments`, `color`, `metallic` (`0..1`), `roughness` (`0..1`), `emissive`, `emissive_strength`, `wireframe`.
- **Camera:** `"camera": { "pos": [0, 2, 7], "target": [0, 0, 0], "fov": 45, "keyframes": [{ "t": 0, "pos": [...] }, ...] }`
- **Lights:** `"lights": [{ "type": "directional"|"point", "pos": [x,y,z], "color": "#FFF", "intensity": 1.2 }]` (default 3-point studio lighting if omitted).
- **Layering:** 3D objects render first with a depth buffer; 2D elements (`text`, `rounded_rect`, `image`) overlay cleanly on top.

## 7. Recommended AI Workflow

1. Generate `video.lv` (or `vcli init video.lv --preset 3d`).
2. Run `vcli validate video.lv --json`. Fix any diagnostics returned.
3. Run `vcli build video.lv -o preview.mp4 --scale 0.5 --fps 24 --json` for a fast draft check.
4. Run `vcli build video.lv -o final.mp4 --json` for full-resolution output.
