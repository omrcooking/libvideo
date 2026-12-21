#pragma once

namespace lv::docs {

inline constexpr const char* kSchemaJson = R"JSON({
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "title": "libvideo (.lv) Draft Video Specification",
  "type": "object",
  "required": ["width", "height", "fps", "duration"],
  "properties": {
    "title": { "type": "string", "description": "Project title" },
    "width": { "type": "integer", "minimum": 16, "maximum": 16384, "default": 1280 },
    "height": { "type": "integer", "minimum": 16, "maximum": 16384, "default": 720 },
    "fps": { "type": "integer", "minimum": 1, "default": 30, "description": "Any FPS >= 1 (24, 30, 60, 90, 120, 240, ...)" },
    "duration": { "type": "number", "exclusiveMinimum": 0, "description": "Total video duration in seconds" },
    "background": { "type": "string", "description": "Hex color (#RRGGBB or #RRGGBBAA)" },
    "background2": { "type": "string", "description": "Optional gradient end hex color" },
    "background_angle": { "type": "number", "default": 135, "description": "Gradient angle in degrees" },
    "font": { "type": "string", "description": "Optional default TTF/OTF font path" },
    "output": { "type": "string", "description": "Optional default output video path" },
    "elements": {
      "type": "array",
      "items": { "$ref": "#/$defs/element" }
    },
    "scenes": {
      "type": "array",
      "description": "Optional sequential scenes. Auto-calculates start/end times from duration.",
      "items": {
        "type": "object",
        "properties": {
          "start": { "type": "number" },
          "duration": { "type": "number", "default": 3.0 },
          "end": { "type": "number" },
          "background": { "type": "string" },
          "background2": { "type": "string" },
          "background_angle": { "type": "number" },
          "elements": { "type": "array", "items": { "$ref": "#/$defs/element" } }
        }
      }
    },
    "audio": {
      "type": "array",
      "items": {
        "type": "object",
        "required": ["src"],
        "properties": {
          "src": { "type": "string" },
          "start": { "type": "number", "default": 0 },
          "volume": { "type": "number", "default": 1.0 },
          "fade_in": { "type": "number", "default": 0 },
          "fade_out": { "type": "number", "default": 0 },
          "trim_start": { "type": "number", "default": 0 },
          "trim_end": { "type": "number" }
        }
      }
    }
  },
  "$defs": {
    "element": {
      "type": "object",
      "required": ["type"],
      "properties": {
        "id": { "type": "string" },
        "type": { "enum": ["rect", "rounded_rect", "circle", "line", "text", "image", "box", "sphere", "cylinder", "cone", "torus", "plane", "mesh"] },
        "start": { "type": "number", "default": 0 },
        "end": { "type": "number", "description": "Defaults to project/scene end" },
        "duration": { "type": "number", "description": "Alternative to end: start + duration" },
        "delay": { "type": "number", "description": "Inside scenes[], offset from scene start" },
        "z": { "type": "integer", "default": 0, "description": "Draw order (higher draws on top)" },
        "anchor": {
          "enum": ["top-left", "top-center", "top-right", "center-left", "center", "center-right", "bottom-left", "bottom-center", "bottom-right"],
          "default": "top-left"
        },
        "x": { "type": "number", "default": 0 },
        "y": { "type": "number", "default": 0 },
        "x2": { "type": "number", "description": "End X for type=line" },
        "y2": { "type": "number", "description": "End Y for type=line" },
        "w": { "type": "number", "description": "Width in pixels (alias: width)" },
        "h": { "type": "number", "description": "Height in pixels (alias: height)" },
        "r": { "type": "number", "description": "Radius in pixels for type=circle" },
        "radius": { "type": "number", "description": "Corner radius for rect/rounded_rect/image" },
        "stroke_width": { "type": "number", "default": 0 },
        "stroke_color": { "type": "string", "default": "#FFFFFF" },
        "color": { "type": "string", "default": "#FFFFFF", "description": "Hex color (alias: fill)" },
        "color2": { "type": "string", "description": "Optional gradient end color" },
        "gradient_angle": { "type": "number", "default": 0 },
        "opacity": { "type": "number", "minimum": 0, "maximum": 1, "default": 1.0 },
        "rotation": { "type": "number", "default": 0, "description": "Degrees clockwise" },
        "scale": { "type": "number", "default": 1.0 },
        "text": { "type": "string", "description": "UTF-8 text content for type=text" },
        "font": { "type": "string", "description": "Optional TTF/OTF path for type=text" },
        "font_size": { "type": "number", "default": 48 },
        "align": { "enum": ["left", "center", "right"], "default": "left" },
        "line_height": { "type": "number", "default": 1.25 },
        "max_width": { "type": "number", "default": 0, "description": "Word wrap width (0 = no wrap)" },
        "src": { "type": "string", "description": "Image path (PNG/JPG/BMP/TGA) or 3D model path (.glb, .gltf, .obj, .fbx) for type=mesh/model" },
        "fit": { "enum": ["cover", "contain", "stretch"], "default": "cover" },
        "pos": { "type": "array", "items": { "type": "number" }, "description": "3D position [x, y, z]" },
        "rot": { "type": "array", "items": { "type": "number" }, "description": "3D rotation [rx, ry, rz] in degrees" },
        "scale3": { "type": "array", "items": { "type": "number" }, "description": "3D scale [sx, sy, sz]" },
        "size": { "type": "array", "items": { "type": "number" }, "description": "3D box size [w, h, d]" },
        "d": { "type": "number", "description": "3D depth for box/plane" },
        "tube": { "type": "number", "description": "Minor radius for torus" },
        "segments": { "type": "integer", "default": 32, "description": "Tessellation segments for 3D primitives" },
        "metallic": { "type": "number", "minimum": 0, "maximum": 1, "default": 0.15 },
        "roughness": { "type": "number", "minimum": 0, "maximum": 1, "default": 0.45 },
        "emissive": { "type": "string", "description": "Optional 3D emissive glow hex color" },
        "emissive_strength": { "type": "number", "default": 0.0 },
        "wireframe": { "type": "boolean", "default": false },
        "relative_keyframes": { "type": "boolean", "default": false },
        "keyframes": {
          "type": "array",
          "items": {
            "type": "object",
            "required": ["t"],
            "properties": {
              "t": { "type": "number" },
              "easing": { "enum": ["linear", "ease_in", "ease_out", "ease_in_out", "ease_out_back", "ease_out_bounce", "step"], "default": "linear" },
              "x": { "type": "number" }, "y": { "type": "number" },
              "x2": { "type": "number" }, "y2": { "type": "number" },
              "w": { "type": "number" }, "h": { "type": "number" },
              "r": { "type": "number" }, "radius": { "type": "number" },
              "stroke_width": { "type": "number" },
              "opacity": { "type": "number" },
              "rotation": { "type": "number" },
              "scale": { "type": "number" },
              "font_size": { "type": "number" },
              "color": { "type": "string" },
              "color2": { "type": "string" },
              "pos": { "type": "array", "items": { "type": "number" } },
              "rot": { "type": "array", "items": { "type": "number" } },
              "scale3": { "type": "array", "items": { "type": "number" } },
              "metallic": { "type": "number" },
              "roughness": { "type": "number" },
              "emissive_strength": { "type": "number" }
            }
          }
        }
      }
    }
  }
}
)JSON";

inline constexpr const char* kAiGuide = R"MD(libvideo (vcli) — AI Quick Reference
=====================================
Coordinate system: Top-left (0, 0) in pixels, bottom-right (width, height).
Format: .lv files are JSON (optional // and /* */ comments allowed).

Element types:
  rect, rounded_rect  -> x, y, w, h, radius, color, color2, gradient_angle, stroke_width, stroke_color
  circle              -> x, y, r, color, color2, stroke_width, stroke_color
  line                -> x, y, x2, y2, stroke_width, color
  text                -> x, y, text (UTF-8), font_size, color, align (left|center|right), max_width, line_height, font
  image               -> x, y, w, h, src, fit (cover|contain|stretch), radius

3D element types (right-handed world: +X right, +Y up, +Z toward camera):
  box, sphere, cylinder, cone, torus, plane, mesh/model (.glb, .gltf, .obj, .fbx via src)
  Props: pos [x,y,z], rot [rx,ry,rz], scale3 [sx,sy,sz], size [w,h,d], r, tube, segments,
         color, metallic (0..1), roughness (0..1), emissive, emissive_strength, wireframe
  Camera: "camera": { "pos": [0,2,7], "target": [0,0,0], "fov": 45, "keyframes": [...] }
  Lights: "lights": [{ "type": "directional|point", "pos": [x,y,z], "color": "#FFF", "intensity": 1.2 }]
  (3D objects render first with depth buffer; 2D text/UI overlays cleanly on top!)

Common properties:
  start, end (or duration), z (layer order), anchor (top-left|center|...), opacity (0..1), rotation (deg), scale
  keyframes: [{ "t": 0.0, "x": 100, "opacity": 0 }, { "t": 0.6, "x": 640, "opacity": 1, "easing": "ease_out_back" }]

Easings: linear, ease_in, ease_out, ease_in_out, ease_out_back, ease_out_bounce, step

Scenes (optional sequential timeline):
  "scenes": [{ "duration": 3.0, "background": "#0F172A", "elements": [...] }, ...]

Audio (optional, muxed via ffmpeg):
  "audio": [{ "src": "bgm.mp3", "start": 0.0, "volume": 0.7, "fade_in": 0.5, "fade_out": 1.0 }]

CLI workflow for AI agents:
  1. vcli init draft.lv                # create starter file (presets: hello, shorts, 3d)
  2. vcli validate draft.lv --json     # verify schema & asset paths (JSON errors + suggestions)
  3. vcli build draft.lv -o out.mp4    # fast GPU OpenGL render -> MP4/WebM/MOV/GIF
     Flags: --res 8k|4k|2k|1080p|720p|480p|240p|144p|WxH  --fps 1..N  --format mp4|webm|mov|gif  --scale 0.5  --preview  --hwaccel auto|nvenc|qsv|amf|videotoolbox|none  --preset ultrafast  --crf 23  --json
  4. vcli preview draft.lv             # interactive OpenGL preview window
  5. vcli schema                       # full JSON Schema
)MD";

inline constexpr const char* kTemplateHello = R"JSON({
  // libvideo starter project — edit coordinates, text, images, and audio
  "title": "Hello libvideo",
  "width": 1280,
  "height": 720,
  "fps": 30,
  "duration": 5.0,
  "background": "#0B1020",
  "background2": "#182442",
  "background_angle": 135,
  "elements": [
    {
      "id": "card",
      "type": "rounded_rect",
      "anchor": "center",
      "x": 640,
      "y": 360,
      "w": 880,
      "h": 340,
      "radius": 28,
      "color": "#1E293B",
      "stroke_width": 2,
      "stroke_color": "#38BDF8",
      "z": 1,
      "keyframes": [
        { "t": 0.0, "scale": 0.85, "opacity": 0.0 },
        { "t": 0.55, "scale": 1.0, "opacity": 0.95, "easing": "ease_out_back" },
        { "t": 4.4, "scale": 1.0, "opacity": 0.95 },
        { "t": 5.0, "scale": 0.95, "opacity": 0.0, "easing": "ease_in" }
      ]
    },
    {
      "id": "headline",
      "type": "text",
      "anchor": "center",
      "x": 640,
      "y": 325,
      "text": "Hello, libvideo!",
      "font_size": 76,
      "color": "#F8FAFC",
      "align": "center",
      "z": 2,
      "keyframes": [
        { "t": 0.2, "y": 360, "opacity": 0.0 },
        { "t": 0.75, "y": 325, "opacity": 1.0, "easing": "ease_out" },
        { "t": 4.4, "opacity": 1.0 },
        { "t": 4.9, "opacity": 0.0, "easing": "ease_in" }
      ]
    },
    {
      "id": "subtitle",
      "type": "text",
      "anchor": "center",
      "x": 640,
      "y": 415,
      "text": "GPU-accelerated OpenGL draft videos authored by AI",
      "font_size": 28,
      "color": "#38BDF8",
      "align": "center",
      "z": 2,
      "keyframes": [
        { "t": 0.45, "opacity": 0.0 },
        { "t": 1.0, "opacity": 1.0, "easing": "ease_out" },
        { "t": 4.4, "opacity": 1.0 },
        { "t": 4.9, "opacity": 0.0, "easing": "ease_in" }
      ]
    }
  ]
}
)JSON";

inline constexpr const char* kTemplateShorts = R"JSON({
  "title": "Vertical Short Template",
  "width": 1080,
  "height": 1920,
  "fps": 30,
  "background": "#090D16",
  "scenes": [
    {
      "duration": 2.5,
      "background": "#0F172A",
      "background2": "#1E1B4B",
      "elements": [
        {
          "type": "text",
          "anchor": "center",
          "x": 540,
          "y": 900,
          "text": "HOOK\nSTART HERE",
          "font_size": 104,
          "color": "#F8FAFC",
          "align": "center",
          "max_width": 900
        }
      ]
    },
    {
      "duration": 2.5,
      "background": "#111827",
      "background2": "#064E3B",
      "elements": [
        {
          "type": "circle",
          "anchor": "center",
          "x": 540,
          "y": 820,
          "r": 140,
          "color": "#10B981"
        },
        {
          "type": "text",
          "anchor": "center",
          "x": 540,
          "y": 1120,
          "text": "Call to Action",
          "font_size": 72,
          "color": "#ECFDF5",
          "align": "center"
        }
      ]
    }
  ]
}
)JSON";

} // namespace lv::docs
