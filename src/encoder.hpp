#pragma once

#include "scene.hpp"

#include <cstddef>
#include <cstdio>
#include <string>

namespace lv {

struct EncodeOptions {
    std::string output_path;
    std::string format;        // "mp4", "webm", "mov", "gif" (auto-detected from extension if empty)
    int width = 1280;
    int height = 720;
    int output_width = 0;   // If > 0 and != width, apply high-quality Lanczos + CAS-style upscale
    int output_height = 0;
    int fps = 30;
    double duration = 5.0;
    std::string hwaccel = "auto"; // "auto", "none", "nvenc", "qsv", "amf", "videotoolbox"
    std::string preset = "ultrafast";
    int crf = 23;
    bool quiet = false;
};

class FFmpegEncoder {
public:
    FFmpegEncoder() = default;
    ~FFmpegEncoder();

    FFmpegEncoder(const FFmpegEncoder&) = delete;
    FFmpegEncoder& operator=(const FFmpegEncoder&) = delete;

    static bool is_ffmpeg_available();
    static std::string detect_best_h264_encoder(const std::string& hwaccel_pref);
    static std::string infer_format(const std::string& output_path, const std::string& explicit_fmt);

    bool open(const EncodeOptions& opts, const Project& project);
    bool write_frame(const unsigned char* rgba_pixels, size_t byte_count);
    bool close();

    const std::string& chosen_codec() const { return chosen_codec_; }
    const std::string& command_line() const { return cmd_line_; }

private:
    FILE* pipe_ = nullptr;
    std::string chosen_codec_;
    std::string cmd_line_;
    size_t expected_frame_bytes_ = 0;
};

} // namespace lv
