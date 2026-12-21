#pragma once

#include "backend.hpp"
#include "scene.hpp"

#include <string>
#include <vector>

namespace lv {

struct BuildConfig {
    std::string input_path;
    std::string output_path;
    std::string format;        // mp4, webm, mov, gif
    int fps_override = 0;      // 0 = use .lv fps (safe range: 1..1000, GIF max 50)
    int width_override = 0;    // 0 = use .lv width
    int height_override = 0;   // 0 = use .lv height
    float scale = 1.0f;        // resolution multiplier (e.g. 0.5 for fast draft)
    RenderBackend backend = RenderBackend::Auto;
    bool preview = false;      // show live OpenGL window after/during
    bool no_render = false;    // preview only, skip file render
    std::string hwaccel = "auto";
    std::string preset = "ultrafast";
    int crf = 23;
    bool raytrace = false;          // --rt / --raytrace analytical shadows & reflections
    std::string upscale = "off";    // --upscale / --dlss: off|quality|balanced|performance|ultra_performance
    bool json_output = false;
};

struct BuildStats {
    bool ok = false;
    int width = 0;
    int height = 0;
    int fps = 0;
    int frames = 0;
    double elapsed_sec = 0.0;
    double render_fps = 0.0;
    std::string output_path;
    std::string codec;
    std::string backend_requested;
    std::string backend_active;
    bool backend_fallback = false;
    bool raytrace = false;
    std::string upscale_mode = "off";
    int internal_width = 0;
    int internal_height = 0;
    std::string gl_renderer;
    std::string error_message;
    std::vector<std::string> warnings;
};

BuildStats run_render(const Project& project, const BuildConfig& cfg);
int run_preview(const Project& project, float scale = 1.0f);

} // namespace lv
