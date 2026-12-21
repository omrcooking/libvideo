#include "encoder.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <vector>

#if defined(_WIN32)
  #include <fcntl.h>
  #include <io.h>
  #define LV_POPEN  _popen
  #define LV_PCLOSE _pclose
#else
  #define LV_POPEN  popen
  #define LV_PCLOSE pclose
#endif

namespace fs = std::filesystem;

namespace lv {

namespace {

std::string to_lower_str(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string shell_quote(const std::string& s) {
#if defined(_WIN32)
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else out += c;
    }
    out += "\"";
    return out;
#else
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
#endif
}

std::string capture_cmd(const char* cmd) {
    std::string result;
#if defined(_WIN32)
    FILE* f = _popen(cmd, "r");
#else
    FILE* f = popen(cmd, "r");
#endif
    if (!f) return result;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), f)) {
        result += buf;
    }
    LV_PCLOSE(f);
    return result;
}

std::string format_double(double v) {
    std::ostringstream oss;
    oss.precision(3);
    oss << std::fixed << v;
    return oss.str();
}

} // namespace

FFmpegEncoder::~FFmpegEncoder() {
    close();
}

bool FFmpegEncoder::is_ffmpeg_available() {
#if defined(_WIN32)
    int rc = std::system("ffmpeg -version >NUL 2>&1");
#else
    int rc = std::system("ffmpeg -version >/dev/null 2>&1");
#endif
    return rc == 0;
}

std::string FFmpegEncoder::infer_format(const std::string& output_path, const std::string& explicit_fmt) {
    if (!explicit_fmt.empty()) return to_lower_str(explicit_fmt);
    std::string ext = to_lower_str(fs::path(output_path).extension().string());
    if (ext == ".webm") return "webm";
    if (ext == ".mov") return "mov";
    if (ext == ".gif") return "gif";
    return "mp4";
}

std::string FFmpegEncoder::detect_best_h264_encoder(const std::string& hwaccel_pref) {
    std::string pref = to_lower_str(hwaccel_pref);
    if (pref == "none" || pref == "cpu" || pref == "software" || pref == "libx264") {
        return "libx264";
    }

#if defined(_WIN32)
    std::string encoders = capture_cmd("ffmpeg -hide_banner -encoders 2>NUL");
#else
    std::string encoders = capture_cmd("ffmpeg -hide_banner -encoders 2>/dev/null");
#endif

    auto has = [&](const char* name) {
        return encoders.find(name) != std::string::npos;
    };

    if (pref == "nvenc" && has("h264_nvenc")) return "h264_nvenc";
    if (pref == "qsv" && has("h264_qsv")) return "h264_qsv";
    if (pref == "amf" && has("h264_amf")) return "h264_amf";
    if ((pref == "videotoolbox" || pref == "vt") && has("h264_videotoolbox")) return "h264_videotoolbox";

    if (pref == "auto") {
        // On macOS, VideoToolbox is universally available and blazing fast
#if defined(__APPLE__)
        if (has("h264_videotoolbox")) return "h264_videotoolbox";
#endif
        // On Linux/Windows, libx264 ultrafast is reliably present without probing GPU drivers
        // Users can explicitly pass --hwaccel nvenc|qsv|amf for GPU encoding
        return "libx264";
    }
    return "libx264";
}

bool FFmpegEncoder::open(const EncodeOptions& opts, const Project& project) {
    close();

    std::string fmt = infer_format(opts.output_path, opts.format);
    expected_frame_bytes_ = static_cast<size_t>(opts.width) * static_cast<size_t>(opts.height) * 4;

    // Ensure output parent directory exists
    fs::path out_p(opts.output_path);
    if (out_p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(out_p.parent_path(), ec);
    }

    std::ostringstream cmd;
    cmd << "ffmpeg -y -hide_banner";
    cmd << (opts.quiet ? " -loglevel error" : " -loglevel warning");

    // Raw RGBA video input from stdin (already top-to-bottom thanks to flipped FBO ortho!)
    cmd << " -f rawvideo -pix_fmt rgba"
        << " -s " << opts.width << "x" << opts.height
        << " -r " << opts.fps
        << " -i pipe:0";

    // Optional audio inputs
    bool has_audio = (fmt != "gif") && !project.audio.empty();
    if (has_audio) {
        for (const auto& tr : project.audio) {
            std::string resolved = resolve_asset_path(project.base_dir, tr.src);
            if (tr.trim_start > 0.0) {
                cmd << " -ss " << format_double(tr.trim_start);
            }
            if (tr.trim_end.has_value() && *tr.trim_end > tr.trim_start) {
                cmd << " -to " << format_double(*tr.trim_end);
            }
            cmd << " -i " << shell_quote(resolved);
        }

        // Build audio filter graph (delay + volume + fade + mix)
        std::ostringstream fc;
        for (size_t i = 0; i < project.audio.size(); ++i) {
            const auto& tr = project.audio[i];
            int input_idx = static_cast<int>(i) + 1;
            fc << "[" << input_idx << ":a]";
            std::vector<std::string> chain;
            if (std::abs(tr.volume - 1.0f) > 0.001f) {
                chain.push_back("volume=" + format_double(tr.volume));
            }
            if (tr.fade_in > 0.0) {
                chain.push_back("afade=t=in:st=0:d=" + format_double(tr.fade_in));
            }
            if (tr.fade_out > 0.0) {
                double fade_st = std::max(0.0, opts.duration - tr.start - tr.fade_out);
                chain.push_back("afade=t=out:st=" + format_double(fade_st) + ":d=" + format_double(tr.fade_out));
            }
            if (tr.start > 0.0) {
                long long ms = static_cast<long long>(tr.start * 1000.0);
                chain.push_back("adelay=" + std::to_string(ms) + "|" + std::to_string(ms));
            }
            if (chain.empty()) {
                chain.push_back("anull");
            }
            for (size_t ci = 0; ci < chain.size(); ++ci) {
                if (ci > 0) fc << ",";
                fc << chain[ci];
            }
            fc << "[a" << i << "];";
        }
        if (project.audio.size() == 1) {
            fc << "[a0]apad[aout]";
        } else {
            for (size_t i = 0; i < project.audio.size(); ++i) {
                fc << "[a" << i << "]";
            }
            fc << "amix=inputs=" << project.audio.size() << ":duration=longest:dropout_transition=0,apad[aout]";
        }

        cmd << " -filter_complex " << shell_quote(fc.str());
        cmd << " -map 0:v -map \"[aout]\"";
    }

    // Video codec selection per format
    if (fmt == "webm") {
        chosen_codec_ = "libvpx-vp9";
        if (opts.output_width > 0 && opts.output_height > 0 &&
            (opts.output_width != opts.width || opts.output_height != opts.height)) {
            cmd << " -vf " << shell_quote(
                "scale=" + std::to_string(opts.output_width) + ":" + std::to_string(opts.output_height) +
                ":flags=lanczos,unsharp=5:5:0.45:5:5:0.0");
        }
        cmd << " -c:v libvpx-vp9 -pix_fmt yuv420p"
            << " -crf " << opts.crf
            << " -b:v 0 -deadline realtime -cpu-used 8 -row-mt 1";
        if (has_audio) {
            cmd << " -c:a libopus -b:a 128k -shortest";
        }
    } else if (fmt == "gif") {
        chosen_codec_ = "gif";
        std::string vf = "split[s0][s1];[s0]palettegen=max_colors=128:stats_mode=single[p];[s1][p]paletteuse=dither=bayer";
        if (opts.output_width > 0 && opts.output_height > 0 &&
            (opts.output_width != opts.width || opts.output_height != opts.height)) {
            vf = "scale=" + std::to_string(opts.output_width) + ":" + std::to_string(opts.output_height) +
                 ":flags=lanczos,unsharp=5:5:0.45:5:5:0.0," + vf;
        }
        cmd << " -vf " << shell_quote(vf) << " -loop 0";
    } else {
        // Optional GPU render-scale -> high-quality Lanczos + CAS-style sharpening upscale (DLSS-ratio mode)
        if (opts.output_width > 0 && opts.output_height > 0 &&
            (opts.output_width != opts.width || opts.output_height != opts.height)) {
            cmd << " -vf " << shell_quote(
                "scale=" + std::to_string(opts.output_width) + ":" + std::to_string(opts.output_height) +
                ":flags=lanczos,unsharp=5:5:0.45:5:5:0.0");
        }
        // mp4 / mov
        std::string enc = detect_best_h264_encoder(opts.hwaccel);
        chosen_codec_ = enc;
        cmd << " -c:v " << enc;
        if (enc == "libx264") {
            cmd << " -preset " << opts.preset
                << " -crf " << opts.crf
                << " -tune fastdecode"
                << " -pix_fmt yuv420p"
                << " -threads 0";
        } else if (enc == "h264_nvenc") {
            cmd << " -preset p1 -tune ll -cq " << opts.crf << " -pix_fmt yuv420p";
        } else if (enc == "h264_qsv") {
            cmd << " -preset veryfast -global_quality " << opts.crf << " -pix_fmt yuv420p";
        } else if (enc == "h264_amf") {
            cmd << " -quality speed -pix_fmt yuv420p";
        } else if (enc == "h264_videotoolbox") {
            cmd << " -q:v 65 -pix_fmt yuv420p";
        }
        if (fmt == "mp4") {
            cmd << " -movflags +faststart";
        }
        if (has_audio) {
            cmd << " -c:a aac -b:a 192k -shortest";
        }
    }

    cmd << " -t " << format_double(opts.duration);
    cmd << " " << shell_quote(opts.output_path);

    cmd_line_ = cmd.str();

#if defined(_WIN32)
    pipe_ = _popen(cmd_line_.c_str(), "wb");
    if (pipe_) {
        _setmode(_fileno(pipe_), _O_BINARY);
    }
#else
    pipe_ = popen(cmd_line_.c_str(), "w");
#endif

    if (!pipe_) {
        std::cerr << "[vcli] Failed to start ffmpeg pipe.\n";
        return false;
    }
    return true;
}

bool FFmpegEncoder::write_frame(const unsigned char* rgba_pixels, size_t byte_count) {
    if (!pipe_ || !rgba_pixels) return false;
    size_t written = std::fwrite(rgba_pixels, 1, byte_count, pipe_);
    return written == byte_count;
}

bool FFmpegEncoder::close() {
    if (!pipe_) return true;
    std::fflush(pipe_);
    int rc = LV_PCLOSE(pipe_);
    pipe_ = nullptr;
    return rc == 0;
}

} // namespace lv
