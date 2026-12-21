#include "../third_party/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
  #include <fcntl.h>
  #include <io.h>
  #define VC_POPEN  _popen
  #define VC_PCLOSE _pclose
#else
  #define VC_POPEN  popen
  #define VC_PCLOSE pclose
#endif

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const char* kVersion = "0.1.0";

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

std::string capture_cmd(const std::string& cmd) {
    std::string out;
    FILE* f = VC_POPEN(cmd.c_str(), "r");
    if (!f) return out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), f)) out += buf;
    VC_PCLOSE(f);
    return out;
}

// --- Minimal zero-dependency CRC32 + PKZIP writer (cross-platform!) ---
uint32_t crc32_compute(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

struct ZipEntry {
    std::string name;
    uint32_t crc = 0;
    uint32_t size = 0;
    uint32_t offset = 0;
};

class ZipWriter {
public:
    bool open(const std::string& path) {
        ofs_.open(path, std::ios::binary);
        return ofs_.is_open();
    }

    void add_bytes(const std::string& name, const uint8_t* data, size_t size) {
        ZipEntry e;
        e.name = name;
        std::replace(e.name.begin(), e.name.end(), '\\', '/');
        e.size = static_cast<uint32_t>(size);
        e.crc = crc32_compute(data, size);
        e.offset = static_cast<uint32_t>(ofs_.tellp());

        // Local file header (STORE method 0 — PNG/MP3 are already compressed!)
        write_u32(0x04034B50u);
        write_u16(20);
        write_u16(0);
        write_u16(0); // method: STORE
        write_u16(0); // mod time
        write_u16(0); // mod date
        write_u32(e.crc);
        write_u32(e.size);
        write_u32(e.size);
        write_u16(static_cast<uint16_t>(e.name.size()));
        write_u16(0);
        ofs_.write(e.name.data(), static_cast<std::streamsize>(e.name.size()));
        if (size > 0) ofs_.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));

        entries_.push_back(e);
    }

    void add_string(const std::string& name, const std::string& content) {
        add_bytes(name, reinterpret_cast<const uint8_t*>(content.data()), content.size());
    }

    void add_file(const std::string& zip_name, const fs::path& file_path) {
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs) return;
        std::vector<uint8_t> buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        add_bytes(zip_name, buf.data(), buf.size());
    }

    void add_empty_dir(const std::string& dir_name) {
        std::string n = dir_name;
        if (n.empty() || n.back() != '/') n.push_back('/');
        add_bytes(n, nullptr, 0);
    }

    void finish() {
        uint32_t cd_start = static_cast<uint32_t>(ofs_.tellp());
        for (const auto& e : entries_) {
            write_u32(0x02014B50u);
            write_u16(20);
            write_u16(20);
            write_u16(0);
            write_u16(0);
            write_u16(0);
            write_u16(0);
            write_u32(e.crc);
            write_u32(e.size);
            write_u32(e.size);
            write_u16(static_cast<uint16_t>(e.name.size()));
            write_u16(0);
            write_u16(0);
            write_u16(0);
            write_u16(0);
            write_u32(0);
            write_u32(e.offset);
            ofs_.write(e.name.data(), static_cast<std::streamsize>(e.name.size()));
        }
        uint32_t cd_size = static_cast<uint32_t>(ofs_.tellp()) - cd_start;
        write_u32(0x06054B50u);
        write_u16(0);
        write_u16(0);
        write_u16(static_cast<uint16_t>(entries_.size()));
        write_u16(static_cast<uint16_t>(entries_.size()));
        write_u32(cd_size);
        write_u32(cd_start);
        write_u16(0);
        ofs_.close();
    }

private:
    void write_u16(uint16_t v) {
        uint8_t b[2] = {static_cast<uint8_t>(v & 0xFF), static_cast<uint8_t>((v >> 8) & 0xFF)};
        ofs_.write(reinterpret_cast<const char*>(b), 2);
    }
    void write_u32(uint32_t v) {
        uint8_t b[4] = {
            static_cast<uint8_t>(v & 0xFF),
            static_cast<uint8_t>((v >> 8) & 0xFF),
            static_cast<uint8_t>((v >> 16) & 0xFF),
            static_cast<uint8_t>((v >> 24) & 0xFF)
        };
        ofs_.write(reinterpret_cast<const char*>(b), 4);
    }

    std::ofstream ofs_;
    std::vector<ZipEntry> entries_;
};

struct VideoMeta {
    int width = 0;
    int height = 0;
    double fps = 30.0;
    double duration = 0.0;
    bool has_audio = false;
    std::string codec;
};

VideoMeta probe_video(const std::string& path) {
    VideoMeta m;
    std::string cmd = "ffprobe -v quiet -print_format json -show_format -show_streams " + shell_quote(path);
    std::string out = capture_cmd(cmd);
    if (out.empty()) return m;
    try {
        json j = json::parse(out);
        if (j.contains("format") && j["format"].contains("duration")) {
            m.duration = std::stod(j["format"]["duration"].get<std::string>());
        }
        if (j.contains("streams") && j["streams"].is_array()) {
            for (const auto& s : j["streams"]) {
                std::string t = s.value("codec_type", "");
                if (t == "video" && m.width == 0) {
                    m.width = s.value("width", 0);
                    m.height = s.value("height", 0);
                    m.codec = s.value("codec_name", "");
                    std::string r = s.value("avg_frame_rate", "30/1");
                    size_t sl = r.find('/');
                    if (sl != std::string::npos) {
                        double num = std::stod(r.substr(0, sl));
                        double den = std::stod(r.substr(sl + 1));
                        if (den > 0) m.fps = num / den;
                    }
                    if (m.duration <= 0 && s.contains("duration")) {
                        m.duration = std::stod(s["duration"].get<std::string>());
                    }
                } else if (t == "audio") {
                    m.has_audio = true;
                }
            }
        }
    } catch (...) {}
    return m;
}

void print_usage() {
    std::cout <<
        "vcutter v" << kVersion << " — Smart frame-splitting & AI video packager (.zip)\n\n"
        "Usage:\n"
        "  vcutter <video.(mp4|mov|webm|mkv)> [options]\n\n"
        "Options:\n"
        "  -o, --output <path.zip>   Output ZIP path (default: <video_name>_vcutter.zip)\n"
        "  --every-sec <F>           Analysis window in seconds (default: 1.0)\n"
        "  --photos <dir>            Optional folder of extra PNG/JPG images -> contentphotos/\n"
        "  --analysis-width <W>      Downscaled width for ultra-fast motion diff (default: 160)\n"
        "  --json                    Machine-readable JSON summary\n"
        "  -h, --help                Show help\n\n"
        "Output ZIP contents:\n"
        "  content.json              Video metadata + selected keyframe timestamps & motion scores\n"
        "  transpile.json            vcli-ready (.lv) draft skeleton referencing extracted frames\n"
        "  frame_<n>.png             Middle frame of the highest-change moment per window\n"
        "  voice.mp3                 Extracted audio track (if present in source video)\n"
        "  contentphotos/            Optional extra PNG/JPG images\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 0;
    }

    std::string input_path;
    std::string output_zip;
    std::string photos_dir;
    double every_sec = 1.0;
    int aw = 160;
    bool json_out = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help" || a == "help") { print_usage(); return 0; }
        else if (a == "-v" || a == "--version" || a == "version") { std::cout << "vcutter v" << kVersion << "\n"; return 0; }
        else if ((a == "-o" || a == "--output") && i + 1 < argc) output_zip = argv[++i];
        else if (a == "--every-sec" && i + 1 < argc) every_sec = std::max(0.2, std::stod(argv[++i]));
        else if (a == "--photos" && i + 1 < argc) photos_dir = argv[++i];
        else if (a == "--analysis-width" && i + 1 < argc) aw = std::max(32, std::stoi(argv[++i]));
        else if (a == "--json") json_out = true;
        else if (a.rfind("-", 0) != 0 && input_path.empty()) input_path = a;
        else {
            std::cerr << "[vcutter] Unknown option: " << a << "\n";
            return 1;
        }
    }

    if (input_path.empty() || !fs::exists(input_path)) {
        std::cerr << "[vcutter] Input video not found: " << input_path << "\n";
        return 1;
    }

    if (output_zip.empty()) {
        fs::path p(input_path);
        output_zip = (p.parent_path() / (p.stem().string() + "_vcutter.zip")).string();
    }

    VideoMeta meta = probe_video(input_path);
    if (meta.width <= 0 || meta.height <= 0) {
        std::cerr << "[vcutter] Could not read video metadata via ffprobe. Ensure ffmpeg/ffprobe are in PATH.\n";
        return 1;
    }
    if (meta.fps <= 0.1) meta.fps = 30.0;
    if (meta.duration <= 0.0) meta.duration = 1.0;

    // Step 1: Fast low-res grayscale/RGB pipe to compute per-frame motion difference (MAD)
    int ah = std::max(32, static_cast<int>(std::round(static_cast<double>(aw) * meta.height / meta.width)));
    size_t frame_bytes = static_cast<size_t>(aw) * static_cast<size_t>(ah);

    std::string pipe_cmd = "ffmpeg -v error -i " + shell_quote(input_path) +
                           " -vf scale=" + std::to_string(aw) + ":" + std::to_string(ah) +
                           " -f rawvideo -pix_fmt gray pipe:1";
    FILE* pipe = VC_POPEN(pipe_cmd.c_str(), "rb");
    if (!pipe) {
        std::cerr << "[vcutter] Failed to open ffmpeg analysis pipe.\n";
        return 1;
    }
#if defined(_WIN32)
    _setmode(_fileno(pipe), _O_BINARY);
#endif

    std::vector<uint8_t> prev(frame_bytes, 0), curr(frame_bytes, 0);
    std::vector<double> diffs;
    int frame_idx = 0;
    while (std::fread(curr.data(), 1, frame_bytes, pipe) == frame_bytes) {
        double mad = 0.0;
        if (frame_idx > 0) {
            uint64_t sum = 0;
            for (size_t i = 0; i < frame_bytes; ++i) {
                int d = static_cast<int>(curr[i]) - static_cast<int>(prev[i]);
                sum += static_cast<uint64_t>(d < 0 ? -d : d);
            }
            mad = static_cast<double>(sum) / static_cast<double>(frame_bytes);
        }
        diffs.push_back(mad);
        prev.swap(curr);
        ++frame_idx;
    }
    VC_PCLOSE(pipe);

    if (diffs.empty()) {
        std::cerr << "[vcutter] No video frames decoded.\n";
        return 1;
    }

    // Step 2: For each window (default 1 second), find the highest-change frame run & pick its exact middle frame!
    struct SelectedFrame {
        int idx = 0;
        int frame_number = 0;
        double time_sec = 0.0;
        double motion_score = 0.0;
        std::string filename;
    };

    int total_frames = static_cast<int>(diffs.size());
    int win_frames = std::max(1, static_cast<int>(std::round(meta.fps * every_sec)));
    std::vector<SelectedFrame> selected;
    int n_windows = (total_frames + win_frames - 1) / win_frames;

    for (int wi = 0; wi < n_windows; ++wi) {
        int start_f = wi * win_frames;
        int end_f = std::min(total_frames, start_f + win_frames);
        if (start_f >= end_f) break;

        // Compute max motion in this window
        double max_d = 0.0;
        int peak_f = (start_f + end_f) / 2;
        for (int f = start_f; f < end_f; ++f) {
            if (diffs[f] > max_d) { max_d = diffs[f]; peak_f = f; }
        }

        // Find the middle of the high-motion burst (>= 70% of peak motion inside this window)
        int burst_first = peak_f;
        int burst_last = peak_f;
        double thresh = max_d * 0.70;
        if (max_d > 0.01) {
            while (burst_first > start_f && diffs[burst_first - 1] >= thresh) --burst_first;
            while (burst_last + 1 < end_f && diffs[burst_last + 1] >= thresh) ++burst_last;
        } else {
            burst_first = start_f;
            burst_last = end_f - 1;
        }
        int mid_f = (burst_first + burst_last) / 2;

        SelectedFrame sf;
        sf.idx = static_cast<int>(selected.size());
        sf.frame_number = mid_f;
        sf.time_sec = static_cast<double>(mid_f) / meta.fps;
        sf.motion_score = max_d;
        sf.filename = "frame_" + std::to_string(sf.idx) + ".png";
        selected.push_back(sf);
    }

    // Create temp directory for PNGs & voice.mp3
    fs::path tmp_dir = fs::temp_directory_path() / ("vcutter_" + std::to_string(std::rand()));
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir, ec);

    // Step 3: Extract selected full-resolution PNG frames
    for (const auto& sf : selected) {
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(4) << sf.time_sec;
        fs::path out_png = tmp_dir / sf.filename;
        std::string fcmd = "ffmpeg -y -v error -ss " + ss.str() +
                           " -i " + shell_quote(input_path) +
                           " -frames:v 1 " + shell_quote(out_png.string());
        std::system(fcmd.c_str());
    }

    // Step 4: Extract voice.mp3 if audio track exists
    bool extracted_audio = false;
    fs::path voice_mp3 = tmp_dir / "voice.mp3";
    if (meta.has_audio) {
        std::string acmd = "ffmpeg -y -v error -i " + shell_quote(input_path) +
                           " -vn -c:a libmp3lame -q:a 2 " + shell_quote(voice_mp3.string());
        if (std::system(acmd.c_str()) == 0 && fs::exists(voice_mp3)) {
            extracted_audio = true;
        }
    }

    // Step 5: Build content.json and transpile.json (vcli-ready .lv draft!)
    json content_frames = json::array();
    json transpile_scenes = json::array();
    for (size_t i = 0; i < selected.size(); ++i) {
        const auto& sf = selected[i];
        double dur = (i + 1 < selected.size())
                         ? std::max(0.1, selected[i + 1].time_sec - sf.time_sec)
                         : std::max(0.1, meta.duration - sf.time_sec);
        content_frames.push_back({
            {"index", sf.idx},
            {"file", sf.filename},
            {"frame_number", sf.frame_number},
            {"time_sec", std::round(sf.time_sec * 1000.0) / 1000.0},
            {"motion_score", std::round(sf.motion_score * 100.0) / 100.0}
        });
        transpile_scenes.push_back({
            {"duration", std::round(dur * 1000.0) / 1000.0},
            {"elements", json::array({
                {
                    {"type", "image"},
                    {"src", sf.filename},
                    {"x", 0}, {"y", 0},
                    {"w", meta.width}, {"h", meta.height},
                    {"fit", "cover"}
                }
            })}
        });
    }

    std::vector<std::string> photo_names;
    if (!photos_dir.empty() && fs::exists(photos_dir) && fs::is_directory(photos_dir)) {
        for (const auto& entry : fs::directory_iterator(photos_dir)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") {
                photo_names.push_back(entry.path().filename().string());
            }
        }
    }

    json content_json = {
        {"generator", "vcutter v" + std::string(kVersion)},
        {"source_file", fs::path(input_path).filename().string()},
        {"width", meta.width},
        {"height", meta.height},
        {"fps", std::round(meta.fps * 100.0) / 100.0},
        {"duration_sec", std::round(meta.duration * 1000.0) / 1000.0},
        {"total_frames_analyzed", total_frames},
        {"window_sec", every_sec},
        {"has_audio", extracted_audio},
        {"audio_file", extracted_audio ? json("voice.mp3") : json(nullptr)},
        {"frames", content_frames},
        {"contentphotos", photo_names}
    };

    json transpile_json = {
        {"title", fs::path(input_path).stem().string() + " (transpiled)"},
        {"width", meta.width},
        {"height", meta.height},
        {"fps", static_cast<int>(std::round(meta.fps))},
        {"scenes", transpile_scenes}
    };
    if (extracted_audio) {
        transpile_json["audio"] = json::array({
            {{"src", "voice.mp3"}, {"start", 0.0}, {"volume", 1.0}}
        });
    }

    // Step 6: Package everything into a single cross-platform .zip!
    ZipWriter zw;
    if (!zw.open(output_zip)) {
        std::cerr << "[vcutter] Cannot create ZIP: " << output_zip << "\n";
        fs::remove_all(tmp_dir, ec);
        return 1;
    }

    zw.add_string("content.json", content_json.dump(2) + "\n");
    zw.add_string("transpile.json", transpile_json.dump(2) + "\n");
    for (const auto& sf : selected) {
        fs::path fp = tmp_dir / sf.filename;
        if (fs::exists(fp)) zw.add_file(sf.filename, fp);
    }
    if (extracted_audio) {
        zw.add_file("voice.mp3", voice_mp3);
    }
    zw.add_empty_dir("contentphotos/");
    if (!photos_dir.empty() && fs::exists(photos_dir) && fs::is_directory(photos_dir)) {
        for (const auto& pn : photo_names) {
            zw.add_file("contentphotos/" + pn, fs::path(photos_dir) / pn);
        }
    }
    zw.finish();

    fs::remove_all(tmp_dir, ec);

    if (json_out) {
        json res = {
            {"ok", true},
            {"output", output_zip},
            {"frames_analyzed", total_frames},
            {"frames_selected", selected.size()},
            {"has_audio", extracted_audio},
            {"contentphotos_count", photo_names.size()}
        };
        std::cout << res.dump(2) << "\n";
    } else {
        std::cout << "Created " << output_zip << "\n"
                  << "  Analyzed: " << total_frames << " frames (" << meta.width << "x" << meta.height
                  << " @ " << std::fixed << std::setprecision(2) << meta.fps << "fps, " << meta.duration << "s)\n"
                  << "  Selected: " << selected.size() << " peak-motion middle frames (frame_0.png .. frame_"
                  << (selected.size() - 1) << ".png)\n"
                  << "  Audio:    " << (extracted_audio ? "voice.mp3 extracted" : "none") << "\n"
                  << "  Files:    content.json, transpile.json, contentphotos/ (" << photo_names.size() << " extra photos)\n";
    }
    return 0;
}
