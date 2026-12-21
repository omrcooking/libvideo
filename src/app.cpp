#include "app.hpp"

#include "encoder.hpp"
#include "gl_loader.hpp"
#include "renderer.hpp"
#include "renderer_dx.hpp"
#include "renderer_vk.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

namespace lv {

namespace {

static bool init_glfw_once() {
    static bool initialized = false;
    if (initialized) return true;
    glfwSetErrorCallback([](int code, const char* desc) {
        std::cerr << "[GLFW " << code << "] " << desc << "\n";
    });
    if (!glfwInit()) return false;
    initialized = true;
    return true;
}

static void configure_gl_hints() {
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if defined(__APPLE__)
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
}

static int make_even(int v) {
    v = std::max(16, v);
    return (v % 2 == 0) ? v : (v + 1);
}

} // namespace

BuildStats run_render(const Project& project, const BuildConfig& cfg) {
    BuildStats stats;

    if (!FFmpegEncoder::is_ffmpeg_available()) {
        stats.error_message = "ffmpeg not found in PATH. Install ffmpeg to render MP4/WebM/GIF videos.";
        return stats;
    }

    int base_w = (cfg.width_override > 0) ? cfg.width_override : project.width;
    int base_h = (cfg.height_override > 0) ? cfg.height_override : project.height;
    int out_w = make_even(static_cast<int>(std::round(base_w * cfg.scale)));
    int out_h = make_even(static_cast<int>(std::round(base_h * cfg.scale)));
    int fps = (cfg.fps_override > 0) ? cfg.fps_override : project.fps;
    fps = std::max(1, fps);

    // DLSS-ratio GPU upscaling (renders at lower internal res + Lanczos/CAS sharpen to target out_w x out_h)
    float up_ratio = 1.0f;
    if (cfg.upscale == "quality") up_ratio = 0.667f;
    else if (cfg.upscale == "balanced") up_ratio = 0.58f;
    else if (cfg.upscale == "performance") up_ratio = 0.50f;
    else if (cfg.upscale == "ultra_performance") up_ratio = 0.333f;

    int render_w = make_even(static_cast<int>(std::round(out_w * up_ratio)));
    int render_h = make_even(static_cast<int>(std::round(out_h * up_ratio)));

    stats.raytrace = cfg.raytrace;
    stats.upscale_mode = cfg.upscale;
    stats.internal_width = render_w;
    stats.internal_height = render_h;

    if (cfg.upscale != "off" || cfg.raytrace) {
        OptionalModules mods = detect_nvidia_modules();
        if ((cfg.upscale != "off" && !mods.dlss_dll_found) || (cfg.raytrace && !mods.rt_dll_found)) {
            std::string missing_msg =
                "NVIDIA DLSS and Ray Tracing DLL files are missing. "
                "These DLL files are not bundled with VCLI. "
                "Please download them from the official NVIDIA source.";
            stats.warnings.push_back(missing_msg);
            if (!cfg.json_output) {
                std::cerr << "[vcli warning] " << missing_msg << "\n";
            }
        }
    }
    if (cfg.upscale != "off") {
        std::string uw = "Upscale/DLSS mode '" + cfg.upscale + "': rendering internally at " +
                         std::to_string(render_w) + "x" + std::to_string(render_h) +
                         " -> Lanczos+CAS upscale to " + std::to_string(out_w) + "x" + std::to_string(out_h) + ".";
        stats.warnings.push_back(uw);
        if (!cfg.json_output) std::cerr << "[vcli info] " << uw << "\n";
    }
    if (cfg.raytrace) {
        std::string rw = "Shader Ray Tracing enabled (--rt): enhanced specular/Fresnel reflections.";
        stats.warnings.push_back(rw);
        if (!cfg.json_output) std::cerr << "[vcli info] " << rw << "\n";
    }

    std::string fmt = FFmpegEncoder::infer_format(cfg.output_path, cfg.format);

    // Resolve requested graphics backend (OpenGL active, detects Vulkan/DX11/DX12 runtimes)
    BackendSelection bsel = resolve_backend(cfg.backend);
    stats.backend_requested = backend_to_string(bsel.requested);
    stats.backend_active = backend_to_string(bsel.active);
    stats.backend_fallback = bsel.used_fallback;
    if (bsel.used_fallback && !bsel.note.empty()) {
        stats.warnings.push_back(bsel.note);
        if (!cfg.json_output) {
            std::cerr << "[vcli warning] " << bsel.note << "\n";
        }
    }

    // Enforce safe max FPS so the output video container stays valid & playable
    if (fmt == "gif" && fps > 50) {
        std::string w = "GIF format supports at most 50 FPS safely (10ms frame delay). Clamping FPS from " +
                        std::to_string(fps) + " to 50.";
        stats.warnings.push_back(w);
        if (!cfg.json_output) std::cerr << "[vcli warning] " << w << "\n";
        fps = 50;
    } else if (fps > 1000) {
        std::string w = "Maximum safe video FPS is 1000 (container timebase limit). Clamping FPS from " +
                        std::to_string(fps) + " to 1000.";
        stats.warnings.push_back(w);
        if (!cfg.json_output) std::cerr << "[vcli warning] " << w << "\n";
        fps = 1000;
    } else if (fps > 240) {
        std::string w = "FPS > 240 (" + std::to_string(fps) +
                        ") may drop frames or fail to decode in some browsers/players. Recommended max: 120-240 FPS.";
        stats.warnings.push_back(w);
        if (!cfg.json_output) std::cerr << "[vcli warning] " << w << "\n";
    }

    int total_frames = std::max(1, static_cast<int>(std::round(project.duration * fps)));

    // Heavy resolution / FPS warning (4K+ or >60 FPS)
    long long pixels = static_cast<long long>(out_w) * static_cast<long long>(out_h);
    bool is_4k_plus = (pixels >= 3840LL * 2160LL);
    bool is_high_fps = (fps > 60);
    if (is_4k_plus || is_high_fps) {
        double mp_per_sec = (static_cast<double>(pixels) * fps) / 1e6;
        double est_low_mb = std::max(0.5, (mp_per_sec * project.duration) * 0.025);
        double est_high_mb = std::max(1.5, (mp_per_sec * project.duration) * 0.12);
        std::ostringstream ws;
        ws << std::fixed << std::setprecision(1)
           << "High render load (" << out_w << "x" << out_h << " @ " << fps << "fps, "
           << total_frames << " frames): expect longer render time and larger output (~"
           << est_low_mb << "-" << est_high_mb << " MB est.). "
           << "For faster drafts, use --res 1080p --fps 30 or --scale 0.5.";
        stats.warnings.push_back(ws.str());
        if (!cfg.json_output) {
            std::cerr << "[vcli warning] " << ws.str() << "\n";
        }
    }

#if defined(LV_ENABLE_VULKAN)
    if (!cfg.preview && bsel.active == RenderBackend::Vulkan) {
        BuildConfig adj = cfg;
        adj.fps_override = fps;
        BuildStats vs = run_render_vulkan(project, adj);
        vs.warnings.insert(vs.warnings.begin(), stats.warnings.begin(), stats.warnings.end());
        return vs;
    }
#endif

#if defined(_WIN32)
    if (!cfg.preview && (bsel.active == RenderBackend::DX11 || bsel.active == RenderBackend::DX12)) {
        BuildConfig adj = cfg;
        adj.fps_override = fps;
        BuildStats ds = (bsel.active == RenderBackend::DX12)
                            ? run_render_dx12(project, adj)
                            : run_render_dx11(project, adj);
        ds.warnings.insert(ds.warnings.begin(), stats.warnings.begin(), stats.warnings.end());
        return ds;
    }
#endif

    stats.width = out_w;
    stats.height = out_h;
    stats.fps = fps;
    stats.frames = total_frames;
    stats.output_path = cfg.output_path;

    // For OpenGL path, use render_w / render_h as the internal FBO size when upscale is active
    out_w = render_w;
    out_h = render_h;

    if (!init_glfw_once()) {
        stats.error_message = "Failed to initialize GLFW.";
        return stats;
    }

    configure_gl_hints();
    glfwWindowHint(GLFW_VISIBLE, cfg.preview ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

    std::string win_title = "libvideo render — " + project.title;
    GLFWwindow* win = glfwCreateWindow(out_w, out_h, win_title.c_str(), nullptr, nullptr);
    if (!win) {
        stats.error_message = "Failed to create OpenGL 3.3 Core context. Ensure GPU/Mesa drivers are available.";
        return stats;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(0); // Uncapped render speed!

    if (!gl::load()) {
        glfwDestroyWindow(win);
        stats.error_message = "Failed to load OpenGL 3.3 functions.";
        return stats;
    }

    const GLubyte* renderer_str = gl::getString(GL_RENDERER);
    if (renderer_str) stats.gl_renderer = reinterpret_cast<const char*>(renderer_str);

    // Create scaled copy of project if output resolution differs from .lv resolution
    Project render_proj = project;
    if (out_w != project.width || out_h != project.height) {
        float sx = static_cast<float>(out_w) / static_cast<float>(project.width);
        float sy = static_cast<float>(out_h) / static_cast<float>(project.height);
        float s = std::min(sx, sy);
        render_proj.width = out_w;
        render_proj.height = out_h;
        for (auto& e : render_proj.elements) {
            e.x *= sx; e.y *= sy;
            e.x2 *= sx; e.y2 *= sy;
            e.w *= sx; e.h *= sy;
            e.r *= s; e.radius *= s;
            e.stroke_width *= s;
            e.font_size *= s;
            e.max_width *= sx;
            for (auto& kf : e.keyframes) {
                if (kf.x) *kf.x *= sx;
                if (kf.y) *kf.y *= sy;
                if (kf.x2) *kf.x2 *= sx;
                if (kf.y2) *kf.y2 *= sy;
                if (kf.w) *kf.w *= sx;
                if (kf.h) *kf.h *= sy;
                if (kf.r) *kf.r *= s;
                if (kf.radius) *kf.radius *= s;
                if (kf.stroke_width) *kf.stroke_width *= s;
                if (kf.font_size) *kf.font_size *= s;
            }
        }
    }

    Renderer renderer;
    if (!renderer.init(out_w, out_h)) {
        glfwDestroyWindow(win);
        stats.error_message = "Failed to initialize OpenGL renderer shaders.";
        return stats;
    }
    renderer.preload_assets(render_proj);

    // Offscreen Framebuffer Object (FBO) + Depth Renderbuffer for 3D rendering
    GLuint fbo = 0, fbo_tex = 0, depth_rbo = 0;
    gl::genFramebuffers(1, &fbo);
    gl::bindFramebuffer(GL_FRAMEBUFFER, fbo);

    gl::genTextures(1, &fbo_tex);
    gl::bindTexture(GL_TEXTURE_2D, fbo_tex);
    gl::texImage2D(GL_TEXTURE_2D, 0, GL_RGBA, out_w, out_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);

    gl::genRenderbuffers(1, &depth_rbo);
    gl::bindRenderbuffer(GL_RENDERBUFFER, depth_rbo);
    gl::renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, out_w, out_h);
    gl::framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_rbo);

    if (gl::checkFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gl::deleteRenderbuffers(1, &depth_rbo);
        gl::deleteTextures(1, &fbo_tex);
        gl::deleteFramebuffers(1, &fbo);
        glfwDestroyWindow(win);
        stats.error_message = "Offscreen FBO is incomplete.";
        return stats;
    }

    // Double-buffered Pixel Buffer Objects (PBOs) for async GPU -> CPU readback
    size_t frame_bytes = static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4;
    GLuint pbos[2] = {0, 0};
    gl::genBuffers(2, pbos);
    for (int i = 0; i < 2; ++i) {
        gl::bindBuffer(GL_PIXEL_PACK_BUFFER, pbos[i]);
        gl::bufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(frame_bytes), nullptr, GL_STREAM_READ);
    }
    gl::bindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    gl::pixelStorei(GL_PACK_ALIGNMENT, 1);

    EncodeOptions eopts;
    eopts.output_path = cfg.output_path;
    eopts.format = cfg.format;
    eopts.width = render_w;
    eopts.height = render_h;
    eopts.output_width = out_w;
    eopts.output_height = out_h;
    eopts.fps = fps;
    eopts.duration = project.duration;
    eopts.hwaccel = cfg.hwaccel;
    eopts.preset = cfg.preset;
    eopts.crf = cfg.crf;
    eopts.quiet = cfg.json_output;

    FFmpegEncoder encoder;
    if (!encoder.open(eopts, project)) {
        gl::deleteBuffers(2, pbos);
        gl::deleteRenderbuffers(1, &depth_rbo);
        gl::deleteTextures(1, &fbo_tex);
        gl::deleteFramebuffers(1, &fbo);
        glfwDestroyWindow(win);
        stats.error_message = "Failed to open FFmpeg encoding pipe.";
        return stats;
    }
    stats.codec = encoder.chosen_codec();

    auto t0 = std::chrono::steady_clock::now();
    bool write_ok = true;
    int pbo_idx = 0;

    for (int frame = 0; frame < total_frames; ++frame) {
        double time_sec = static_cast<double>(frame) / static_cast<double>(fps);

        // Render into offscreen FBO with flipped Y (top-to-bottom layout for zero-copy FFmpeg pipe)
        gl::bindFramebuffer(GL_FRAMEBUFFER, fbo);
        renderer.render_frame(render_proj, time_sec, /*flip_y=*/true);

        // Trigger async GPU -> PBO transfer for current frame
        int next_idx = (pbo_idx + 1) & 1;
        gl::bindBuffer(GL_PIXEL_PACK_BUFFER, pbos[pbo_idx]);
        gl::readPixels(0, 0, out_w, out_h, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

        // Meanwhile, map and write PREVIOUS frame (already transferred) to FFmpeg pipe
        if (frame > 0) {
            gl::bindBuffer(GL_PIXEL_PACK_BUFFER, pbos[next_idx]);
            void* ptr = gl::mapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
            if (ptr) {
                if (!encoder.write_frame(static_cast<const unsigned char*>(ptr), frame_bytes)) {
                    write_ok = false;
                }
                gl::unmapBuffer(GL_PIXEL_PACK_BUFFER);
            } else {
                write_ok = false;
            }
        }
        gl::bindBuffer(GL_PIXEL_PACK_BUFFER, 0);

        // Optional live window blit while rendering
        if (cfg.preview) {
            gl::bindFramebuffer(GL_FRAMEBUFFER, 0);
            renderer.render_frame(render_proj, time_sec, /*flip_y=*/false);
            glfwSwapBuffers(win);
            glfwPollEvents();
            if (glfwWindowShouldClose(win)) break;
        }

        if (!cfg.json_output && (frame % std::max(1, fps / 2) == 0 || frame + 1 == total_frames)) {
            int pct = static_cast<int>(std::round(100.0 * (frame + 1) / total_frames));
            std::cerr << "\r[vcli] Rendering " << (frame + 1) << "/" << total_frames
                      << " (" << pct << "%)" << std::flush;
        }

        pbo_idx = next_idx;
        if (!write_ok) break;
    }

    // Flush the very last buffered PBO frame
    if (write_ok && total_frames > 0) {
        int last_idx = (pbo_idx + 1) & 1;
        gl::bindBuffer(GL_PIXEL_PACK_BUFFER, pbos[last_idx]);
        void* ptr = gl::mapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
        if (ptr) {
            if (!encoder.write_frame(static_cast<const unsigned char*>(ptr), frame_bytes)) {
                write_ok = false;
            }
            gl::unmapBuffer(GL_PIXEL_PACK_BUFFER);
        }
        gl::bindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }

    bool close_ok = encoder.close();
    auto t1 = std::chrono::steady_clock::now();
    stats.elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    stats.render_fps = (stats.elapsed_sec > 1e-6) ? (total_frames / stats.elapsed_sec) : 0.0;

    if (!cfg.json_output) {
        std::cerr << "\n";
    }

    gl::deleteBuffers(2, pbos);
    gl::deleteRenderbuffers(1, &depth_rbo);
    gl::deleteTextures(1, &fbo_tex);
    gl::deleteFramebuffers(1, &fbo);
    renderer.destroy();
    glfwDestroyWindow(win);

    if (!write_ok || !close_ok) {
        stats.error_message = "FFmpeg encoding failed or pipe closed unexpectedly.";
        return stats;
    }

    stats.ok = true;
    return stats;
}

int run_preview(const Project& project, float scale) {
    if (!init_glfw_once()) {
        std::cerr << "[vcli] Failed to initialize GLFW.\n";
        return 1;
    }

    int win_w = make_even(static_cast<int>(std::round(project.width * scale)));
    int win_h = make_even(static_cast<int>(std::round(project.height * scale)));

    // Fit nicely on screen if larger than 1280x720 and user didn't pass custom scale
    if (std::abs(scale - 1.0f) < 1e-4f) {
        const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
        if (mode) {
            float fit = std::min(1.0f, std::min(
                (mode->width * 0.85f) / project.width,
                (mode->height * 0.85f) / project.height));
            win_w = make_even(static_cast<int>(std::round(project.width * fit)));
            win_h = make_even(static_cast<int>(std::round(project.height * fit)));
        }
    }

    configure_gl_hints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    std::string title = "vcli preview — " + project.title + " [Space: Pause | Left/Right: Scrub | R: Restart | Esc: Quit]";
    GLFWwindow* win = glfwCreateWindow(win_w, win_h, title.c_str(), nullptr, nullptr);
    if (!win) {
        std::cerr << "[vcli] Failed to create preview window.\n";
        return 1;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    if (!gl::load()) {
        glfwDestroyWindow(win);
        return 1;
    }

    Renderer renderer;
    if (!renderer.init(project.width, project.height)) {
        glfwDestroyWindow(win);
        return 1;
    }
    renderer.preload_assets(project);

    // For preview we render to an FBO (+ depth buffer for 3D) at native project resolution and blit to the window
    GLuint fbo = 0, fbo_tex = 0, depth_rbo = 0;
    gl::genFramebuffers(1, &fbo);
    gl::bindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl::genTextures(1, &fbo_tex);
    gl::bindTexture(GL_TEXTURE_2D, fbo_tex);
    gl::texImage2D(GL_TEXTURE_2D, 0, GL_RGBA, project.width, project.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);

    gl::genRenderbuffers(1, &depth_rbo);
    gl::bindRenderbuffer(GL_RENDERBUFFER, depth_rbo);
    gl::renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, project.width, project.height);
    gl::framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_rbo);

    struct PreviewState {
        bool paused = false;
        double time_sec = 0.0;
        double duration = 5.0;
    } state;
    state.duration = project.duration;

    glfwSetWindowUserPointer(win, &state);
    glfwSetKeyCallback(win, [](GLFWwindow* w, int key, int, int action, int) {
        if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
        auto* st = static_cast<PreviewState*>(glfwGetWindowUserPointer(w));
        if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_Q) {
            glfwSetWindowShouldClose(w, GLFW_TRUE);
        } else if (key == GLFW_KEY_SPACE && action == GLFW_PRESS) {
            st->paused = !st->paused;
        } else if (key == GLFW_KEY_R && action == GLFW_PRESS) {
            st->time_sec = 0.0;
        } else if (key == GLFW_KEY_LEFT) {
            st->time_sec = std::max(0.0, st->time_sec - 0.5);
        } else if (key == GLFW_KEY_RIGHT) {
            st->time_sec = std::min(st->duration, st->time_sec + 0.5);
        }
    });

    auto last = std::chrono::steady_clock::now();
    while (!glfwWindowShouldClose(win)) {
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - last).count();
        last = now;

        if (!state.paused) {
            state.time_sec += dt;
            if (state.time_sec > project.duration) state.time_sec = 0.0; // loop
        }

        // Render full-res scene to FBO
        gl::bindFramebuffer(GL_FRAMEBUFFER, fbo);
        renderer.render_frame(project, state.time_sec, /*flip_y=*/false);

        // Blit to window framebuffer (scales cleanly on resize!)
        int fb_w = 0, fb_h = 0;
        glfwGetFramebufferSize(win, &fb_w, &fb_h);
        gl::bindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        gl::bindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        gl::blitFramebuffer(0, 0, project.width, project.height, 0, 0, fb_w, fb_h, GL_COLOR_BUFFER_BIT, GL_LINEAR);

        glfwSwapBuffers(win);
        glfwPollEvents();
    }

    gl::deleteRenderbuffers(1, &depth_rbo);
    gl::deleteTextures(1, &fbo_tex);
    gl::deleteFramebuffers(1, &fbo);
    renderer.destroy();
    glfwDestroyWindow(win);
    return 0;
}

} // namespace lv
