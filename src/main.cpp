#include "ai_docs.hpp"
#include "app.hpp"
#include "backend.hpp"
#include "encoder.hpp"
#include "scene.hpp"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const char* kVersion = "0.1.0";

void print_usage() {
    std::cout <<
        "libvideo (vcli) v" << kVersion << " — Fast 2D & 3D OpenGL draft video compiler for AIs\n\n"
        "Usage:\n"
        "  vcli build <file.lv> [options]      Render .lv file to MP4/WebM/MOV/GIF (and optionally preview)\n"
        "  vcli preview <file.lv> [--scale F]  Open real-time OpenGL preview window\n"
        "  vcli validate <file.lv> [--json]    Validate .lv file with AI-friendly diagnostics\n"
        "  vcli info <file.lv> [--json]        Show duration, resolution, elements & assets\n"
        "  vcli init [file.lv] [--preset P]    Create starter .lv file (presets: hello, shorts, 3d)\n"
        "  vcli schema                         Print JSON Schema for .lv files\n"
        "  vcli docs                           Print concise AI quick-reference guide\n"
        "  vcli backends                       List detected graphics APIs (OpenGL/Vulkan/DX11/DX12)\n"
        "  vcli version                        Print version and environment capabilities\n\n"
        "Build options:\n"
        "  -o, --output <path>       Output video path (default: <name>.mp4)\n"
        "  --format <fmt>            Output format: mp4, webm, mov, gif\n"
        "  --res, --quality <preset> 8k, 4k, 2k, 1440p, 1080p, 720p, 480p, 240p, 144p, or WxH\n"
        "  --fps <N>                 Safe FPS: 1..1000 for video (GIF max 50; warns >60 / >240)\n"
        "  --backend <api>           auto, opengl, vulkan, dx11, dx12 (Vulkan/DX fallback to GL)\n"
        "  --rt, --raytrace          Enable shader ray-tracing quality boost (soft shadows/reflections)\n"
        "  --dlss, --upscale <mode>  off, quality (0.67x), balanced (0.58x), performance (0.5x), ultra (0.33x)\n"
        "  --scale <F>               Resolution multiplier (e.g. 0.5 for ultra-fast draft)\n"
        "  --preview                 Show live OpenGL window while rendering\n"
        "  --no-render               Skip video file export (preview only)\n"
        "  --hwaccel <mode>          auto, none, nvenc, qsv, amf, videotoolbox\n"
        "  --preset <p>              x264 preset (default: ultrafast)\n"
        "  --crf <N>                 Quality factor (lower = better, default: 23)\n"
        "  --json                    Machine-readable JSON output\n";
}

bool parse_resolution_preset(const std::string& raw, int& out_w, int& out_h) {
    std::string k = raw;
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (k == "8k" || k == "4320p")  { out_w = 7680; out_h = 4320; return true; }
    if (k == "4k" || k == "2160p" || k == "uhd") { out_w = 3840; out_h = 2160; return true; }
    if (k == "2k" || k == "1440p" || k == "qhd") { out_w = 2560; out_h = 1440; return true; }
    if (k == "1080p" || k == "fhd") { out_w = 1920; out_h = 1080; return true; }
    if (k == "720p"  || k == "hd")  { out_w = 1280; out_h = 720;  return true; }
    if (k == "480p"  || k == "sd")  { out_w = 854;  out_h = 480;  return true; }
    if (k == "240p")                { out_w = 426;  out_h = 240;  return true; }
    if (k == "144p")                { out_w = 256;  out_h = 144;  return true; }

    size_t xpos = k.find('x');
    if (xpos != std::string::npos) {
        try {
            int w = std::stoi(k.substr(0, xpos));
            int h = std::stoi(k.substr(xpos + 1));
            if (w >= 16 && w <= 16384 && h >= 16 && h <= 16384) {
                out_w = w;
                out_h = h;
                return true;
            }
        } catch (...) {}
    }
    return false;
}

void print_diagnostics_text(const std::vector<lv::Diagnostic>& diags) {
    for (const auto& d : diags) {
        std::cerr << "[" << d.severity << "] " << d.path << ": " << d.message;
        if (!d.suggestion.empty()) std::cerr << "\n  hint: " << d.suggestion;
        std::cerr << "\n";
    }
}

json diagnostics_to_json(const std::vector<lv::Diagnostic>& diags) {
    json arr = json::array();
    for (const auto& d : diags) {
        json o;
        o["severity"] = d.severity;
        o["path"] = d.path;
        o["message"] = d.message;
        if (!d.suggestion.empty()) o["suggestion"] = d.suggestion;
        arr.push_back(o);
    }
    return arr;
}

std::string default_output_for(const lv::Project& proj, const std::string& input_path, const std::string& fmt) {
    if (!proj.output.empty()) return lv::resolve_asset_path(proj.base_dir, proj.output);
    fs::path p(input_path);
    std::string ext = fmt.empty() ? ".mp4" : ("." + fmt);
    p.replace_extension(ext);
    return p.string();
}

int cmd_validate(const std::string& path, bool as_json) {
    auto res = lv::load_project(path);
    if (as_json) {
        json out;
        out["ok"] = res.ok;
        out["file"] = path;
        out["diagnostics"] = diagnostics_to_json(res.diagnostics);
        if (res.ok) {
            out["summary"] = {
                {"title", res.project.title},
                {"width", res.project.width},
                {"height", res.project.height},
                {"fps", res.project.fps},
                {"duration", res.project.duration},
                {"elements", res.project.elements.size()},
                {"audio_tracks", res.project.audio.size()}
            };
        }
        std::cout << out.dump(2) << "\n";
    } else {
        print_diagnostics_text(res.diagnostics);
        if (res.ok) {
            std::cout << "OK: " << path << " (" << res.project.width << "x" << res.project.height
                      << " @ " << res.project.fps << "fps, " << res.project.duration << "s, "
                      << res.project.elements.size() << " elements, "
                      << res.project.audio.size() << " audio tracks)\n";
        }
    }
    return res.ok ? 0 : 1;
}

int cmd_info(const std::string& path, bool as_json) {
    auto res = lv::load_project(path);
    if (!res.ok) {
        if (as_json) {
            std::cout << json{{"ok", false}, {"diagnostics", diagnostics_to_json(res.diagnostics)}}.dump(2) << "\n";
        } else {
            print_diagnostics_text(res.diagnostics);
        }
        return 1;
    }
    const auto& p = res.project;
    int total_frames = std::max(1, static_cast<int>(p.duration * p.fps + 0.5));
    if (as_json) {
        json out = {
            {"ok", true},
            {"title", p.title},
            {"width", p.width},
            {"height", p.height},
            {"fps", p.fps},
            {"duration", p.duration},
            {"total_frames", total_frames},
            {"elements", p.elements.size()},
            {"audio_tracks", p.audio.size()}
        };
        std::cout << out.dump(2) << "\n";
    } else {
        std::cout << "Title:    " << p.title << "\n"
                  << "Size:     " << p.width << "x" << p.height << "\n"
                  << "FPS:      " << p.fps << "\n"
                  << "Duration: " << p.duration << "s (" << total_frames << " frames)\n"
                  << "Elements: " << p.elements.size() << "\n"
                  << "Audio:    " << p.audio.size() << " tracks\n";
    }
    return 0;
}

int cmd_init(const std::string& out_path, const std::string& preset) {
    if (fs::exists(out_path)) {
        std::cerr << "[vcli] File already exists: " << out_path << "\n";
        return 1;
    }
    fs::path p(out_path);
    if (p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
    }
    std::ofstream ofs(out_path);
    if (!ofs.is_open()) {
        std::cerr << "[vcli] Cannot write file: " << out_path << "\n";
        return 1;
    }
    if (preset == "shorts" || preset == "vertical") {
        ofs << lv::docs::kTemplateShorts;
    } else if (preset == "3d") {
        ofs << R"JSON({
  "title": "3D Draft Video",
  "width": 1280,
  "height": 720,
  "fps": 30,
  "duration": 4.0,
  "background": "#070B14",
  "camera": {
    "pos": [0, 1.8, 6.0],
    "target": [0, 0, 0],
    "fov": 45
  },
  "elements": [
    {
      "type": "torus",
      "pos": [0, 0, 0],
      "r": 1.2,
      "tube": 0.35,
      "color": "#38BDF8",
      "metallic": 0.8,
      "roughness": 0.25,
      "keyframes": [
        { "t": 0.0, "rot": [15, 0, 0] },
        { "t": 4.0, "rot": [375, 360, 0], "easing": "linear" }
      ]
    },
    {
      "type": "text",
      "anchor": "bottom-center",
      "x": 640,
      "y": 670,
      "text": "libvideo 3D",
      "font_size": 40,
      "color": "#F8FAFC",
      "align": "center"
    }
  ]
}
)JSON";
    } else {
        ofs << lv::docs::kTemplateHello;
    }
    std::cout << "Created " << out_path << " (preset: " << preset << ")\n"
              << "Next:\n"
              << "  vcli validate " << out_path << "\n"
              << "  vcli build " << out_path << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 0;
    }

    std::string cmd = argv[1];
    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        print_usage();
        return 0;
    }
    if (cmd == "schema") {
        std::cout << lv::docs::kSchemaJson;
        return 0;
    }
    if (cmd == "docs" || cmd == "ai-docs") {
        std::cout << lv::docs::kAiGuide;
        return 0;
    }
    if (cmd == "backends") {
        std::cout << "Graphics backends:\n";
        for (const auto& b : lv::detect_backends()) {
            std::cout << "  - " << b.id << " (" << b.name << "): "
                      << (b.native_implemented ? "NATIVE READY" : (b.api_detected ? "runtime detected (fallback to opengl)" : "not detected"))
                      << "\n";
        }
        auto mods = lv::detect_nvidia_modules();
        std::cout << "Optional NVIDIA modules (place in ./modules/ or next to vcli.exe):\n"
                  << "  - DLSS DLL (nvngx_dlss.dll): " << (mods.dlss_dll_found ? mods.dlss_path : "MISSING") << "\n"
                  << "  - Ray Tracing DLL (nvngx_dlssd.dll / dxcompiler.dll): " << (mods.rt_dll_found ? mods.rt_path : "MISSING") << "\n";
        if (!mods.dlss_dll_found || !mods.rt_dll_found) {
            std::cout << "  Note: NVIDIA DLSS and Ray Tracing DLL files are missing. "
                         "These DLL files are not bundled with VCLI. "
                         "Please download them from the official NVIDIA source.\n";
        }
        return 0;
    }
    if (cmd == "version" || cmd == "--version" || cmd == "-v") {
        std::cout << "libvideo (vcli) v" << kVersion << "\n"
                  << "ffmpeg: " << (lv::FFmpegEncoder::is_ffmpeg_available() ? "available" : "MISSING") << "\n";
        if (lv::FFmpegEncoder::is_ffmpeg_available()) {
            std::cout << "default h264 encoder: " << lv::FFmpegEncoder::detect_best_h264_encoder("auto") << "\n";
        }
        std::cout << "backends: ";
        bool first = true;
        for (const auto& b : lv::detect_backends()) {
            if (!b.api_detected) continue;
            if (!first) std::cout << ", ";
            std::cout << b.id << (b.native_implemented ? "*" : "");
            first = false;
        }
        std::cout << " (* = native active)\n";
        return 0;
    }

    if (cmd == "init") {
        std::string target = "video.lv";
        std::string preset = "hello";
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--preset" && i + 1 < argc) preset = argv[++i];
            else if (a.rfind("--", 0) != 0) target = a;
        }
        return cmd_init(target, preset);
    }

    if (cmd == "validate" || cmd == "info") {
        std::string file;
        bool as_json = false;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--json") as_json = true;
            else if (a.rfind("-", 0) != 0) file = a;
        }
        if (file.empty()) {
            std::cerr << "[vcli] Missing <file.lv> argument.\n";
            return 1;
        }
        return (cmd == "validate") ? cmd_validate(file, as_json) : cmd_info(file, as_json);
    }

    if (cmd == "preview") {
        std::string file;
        float scale = 1.0f;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--scale" && i + 1 < argc) scale = std::stof(argv[++i]);
            else if (a.rfind("-", 0) != 0) file = a;
        }
        if (file.empty()) {
            std::cerr << "[vcli] Missing <file.lv> argument.\n";
            return 1;
        }
        auto res = lv::load_project(file);
        print_diagnostics_text(res.diagnostics);
        if (!res.ok) return 1;
        return lv::run_preview(res.project, scale);
    }

    if (cmd == "build") {
        lv::BuildConfig cfg;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if ((a == "-o" || a == "--output") && i + 1 < argc) cfg.output_path = argv[++i];
            else if (a == "--format" && i + 1 < argc) cfg.format = argv[++i];
            else if (a == "--fps" && i + 1 < argc) {
                cfg.fps_override = std::stoi(argv[++i]);
                if (cfg.fps_override < 1) {
                    std::cerr << "[vcli] Invalid --fps value (must be >= 1)\n";
                    return 1;
                }
            }
            else if ((a == "--res" || a == "--quality" || a == "--resolution") && i + 1 < argc) {
                std::string r = argv[++i];
                if (!parse_resolution_preset(r, cfg.width_override, cfg.height_override)) {
                    std::cerr << "[vcli] Unknown resolution '" << r
                              << "'. Use: 8k, 4k, 2k, 1440p, 1080p, 720p, 480p, 240p, 144p, or WxH\n";
                    return 1;
                }
            }
            else if (a == "--backend" && i + 1 < argc) {
                std::string b = argv[++i];
                if (!lv::parse_backend(b, cfg.backend)) {
                    std::cerr << "[vcli] Unknown backend '" << b << "'. Use: auto, opengl, vulkan, dx11, dx12\n";
                    return 1;
                }
            }
            else if (a == "--rt" || a == "--raytrace") {
                cfg.raytrace = true;
            }
            else if ((a == "--dlss" || a == "--upscale") && i + 1 < argc) {
                std::string m = argv[++i];
                std::transform(m.begin(), m.end(), m.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (m == "ultra") m = "ultra_performance";
                if (m != "off" && m != "quality" && m != "balanced" && m != "performance" && m != "ultra_performance") {
                    std::cerr << "[vcli] Unknown upscale/dlss mode '" << m
                              << "'. Use: off, quality, balanced, performance, ultra_performance\n";
                    return 1;
                }
                cfg.upscale = m;
            }
            else if (a == "--scale" && i + 1 < argc) cfg.scale = std::stof(argv[++i]);
            else if (a == "--hwaccel" && i + 1 < argc) cfg.hwaccel = argv[++i];
            else if (a == "--preset" && i + 1 < argc) cfg.preset = argv[++i];
            else if (a == "--crf" && i + 1 < argc) cfg.crf = std::stoi(argv[++i]);
            else if (a == "--preview") cfg.preview = true;
            else if (a == "--no-render") cfg.no_render = true;
            else if (a == "--json") cfg.json_output = true;
            else if (a.rfind("-", 0) != 0 && cfg.input_path.empty()) cfg.input_path = a;
            else {
                std::cerr << "[vcli] Unknown option: " << a << "\n";
                return 1;
            }
        }
        if (cfg.input_path.empty()) {
            std::cerr << "[vcli] Missing <file.lv> argument.\n";
            return 1;
        }

        auto res = lv::load_project(cfg.input_path);
        if (!res.ok) {
            if (cfg.json_output) {
                std::cout << json{{"ok", false}, {"diagnostics", diagnostics_to_json(res.diagnostics)}}.dump(2) << "\n";
            } else {
                print_diagnostics_text(res.diagnostics);
            }
            return 1;
        }
        if (!cfg.json_output && !res.diagnostics.empty()) {
            print_diagnostics_text(res.diagnostics);
        }

        if (cfg.no_render) {
            return lv::run_preview(res.project, cfg.scale);
        }

        if (cfg.output_path.empty()) {
            cfg.output_path = default_output_for(res.project, cfg.input_path, cfg.format);
        }

        auto stats = lv::run_render(res.project, cfg);
        if (cfg.json_output) {
            json out = {
                {"ok", stats.ok},
                {"output", stats.output_path},
                {"width", stats.width},
                {"height", stats.height},
                {"fps", stats.fps},
                {"frames", stats.frames},
                {"elapsed_sec", stats.elapsed_sec},
                {"render_fps", stats.render_fps},
                {"codec", stats.codec},
                {"backend_requested", stats.backend_requested},
                {"backend_active", stats.backend_active},
                {"backend_fallback", stats.backend_fallback},
                {"raytrace", stats.raytrace},
                {"upscale_mode", stats.upscale_mode},
                {"internal_width", stats.internal_width},
                {"internal_height", stats.internal_height},
                {"gl_renderer", stats.gl_renderer},
                {"warnings", stats.warnings}
            };
            if (!stats.ok) out["error"] = stats.error_message;
            std::cout << out.dump(2) << "\n";
        } else {
            if (!stats.ok) {
                std::cerr << "[vcli] Error: " << stats.error_message << "\n";
                return 1;
            }
            std::cout << std::fixed << std::setprecision(2)
                      << "Rendered " << stats.output_path
                      << " (" << stats.width << "x" << stats.height
                      << " @ " << stats.fps << "fps, " << stats.frames << " frames)\n"
                      << "Time: " << stats.elapsed_sec << "s (" << stats.render_fps << " render fps)"
                      << " | Codec: " << stats.codec
                      << (stats.gl_renderer.empty() ? "" : (" | GPU: " + stats.gl_renderer))
                      << "\n";
        }
        return stats.ok ? 0 : 1;
    }

    std::cerr << "[vcli] Unknown command: " << cmd << "\n";
    print_usage();
    return 1;
}
