#include "scene.hpp"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace lv {

namespace {

// Strip // line comments and /* ... */ block comments while preserving strings
std::string strip_json_comments(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    bool in_str = false;
    bool escape = false;
    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (in_str) {
            out.push_back(c);
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }
        if (c == '"') {
            in_str = true;
            out.push_back(c);
            continue;
        }
        if (c == '/' && i + 1 < input.size() && input[i + 1] == '/') {
            while (i < input.size() && input[i] != '\n') ++i;
            if (i < input.size()) out.push_back('\n');
            continue;
        }
        if (c == '/' && i + 1 < input.size() && input[i + 1] == '*') {
            i += 2;
            while (i + 1 < input.size() && !(input[i] == '*' && input[i + 1] == '/')) {
                if (input[i] == '\n') out.push_back('\n');
                ++i;
            }
            ++i;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

Easing parse_easing(const std::string& s, bool* ok = nullptr) {
    std::string k = to_lower(s);
    if (ok) *ok = true;
    if (k == "linear") return Easing::Linear;
    if (k == "ease_in" || k == "easein" || k == "in") return Easing::EaseIn;
    if (k == "ease_out" || k == "easeout" || k == "out") return Easing::EaseOut;
    if (k == "ease_in_out" || k == "easeinout" || k == "in_out" || k == "smooth") return Easing::EaseInOut;
    if (k == "ease_out_back" || k == "back" || k == "pop") return Easing::EaseOutBack;
    if (k == "ease_out_bounce" || k == "bounce") return Easing::EaseOutBounce;
    if (k == "step" || k == "hold") return Easing::Step;
    if (ok) *ok = false;
    return Easing::Linear;
}

ElementType parse_element_type(const std::string& s, bool* ok = nullptr) {
    std::string k = to_lower(s);
    if (ok) *ok = true;
    if (k == "rect" || k == "rectangle") return ElementType::Rect;
    if (k == "rounded_rect" || k == "rounded" || k == "card") return ElementType::RoundedRect;
    if (k == "circle" || k == "dot" || k == "ellipse") return ElementType::Circle;
    if (k == "line" || k == "stroke") return ElementType::Line;
    if (k == "text" || k == "label" || k == "title") return ElementType::Text;
    if (k == "image" || k == "img" || k == "photo") return ElementType::Image;
    // 3D types
    if (k == "box" || k == "cube" || k == "rect3d") return ElementType::Box;
    if (k == "sphere" || k == "ball") return ElementType::Sphere;
    if (k == "cylinder") return ElementType::Cylinder;
    if (k == "cone" || k == "pyramid") return ElementType::Cone;
    if (k == "torus" || k == "donut" || k == "ring3d") return ElementType::Torus;
    if (k == "plane" || k == "floor" || k == "ground") return ElementType::Plane;
    if (k == "mesh" || k == "model" || k == "obj" || k == "glb" || k == "gltf" || k == "fbx") return ElementType::Mesh;
    if (ok) *ok = false;
    return ElementType::Rect;
}

static bool read_vec3(const json& j, const char* key, m3d::Vec3& out) {
    if (!j.contains(key)) return false;
    const auto& v = j[key];
    if (v.is_array() && v.size() >= 3 && v[0].is_number() && v[1].is_number() && v[2].is_number()) {
        out = {v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
        return true;
    }
    if (v.is_number()) {
        float s = v.get<float>();
        out = {s, s, s};
        return true;
    }
    return false;
}

Anchor parse_anchor(const std::string& s, bool* ok = nullptr) {
    std::string k = to_lower(s);
    if (ok) *ok = true;
    if (k == "top-left" || k == "top_left" || k == "tl") return Anchor::TopLeft;
    if (k == "top-center" || k == "top_center" || k == "tc") return Anchor::TopCenter;
    if (k == "top-right" || k == "top_right" || k == "tr") return Anchor::TopRight;
    if (k == "center-left" || k == "center_left" || k == "cl" || k == "left") return Anchor::CenterLeft;
    if (k == "center" || k == "middle" || k == "c") return Anchor::Center;
    if (k == "center-right" || k == "center_right" || k == "cr" || k == "right") return Anchor::CenterRight;
    if (k == "bottom-left" || k == "bottom_left" || k == "bl") return Anchor::BottomLeft;
    if (k == "bottom-center" || k == "bottom_center" || k == "bc") return Anchor::BottomCenter;
    if (k == "bottom-right" || k == "bottom_right" || k == "br") return Anchor::BottomRight;
    if (ok) *ok = false;
    return Anchor::TopLeft;
}

Align parse_align(const std::string& s) {
    std::string k = to_lower(s);
    if (k == "center" || k == "middle") return Align::Center;
    if (k == "right" || k == "end") return Align::Right;
    return Align::Left;
}

FitMode parse_fit(const std::string& s) {
    std::string k = to_lower(s);
    if (k == "contain" || k == "fit") return FitMode::Contain;
    if (k == "stretch" || k == "fill") return FitMode::Stretch;
    return FitMode::Cover;
}

void push_err(std::vector<Diagnostic>& diags, const std::string& path,
              const std::string& msg, const std::string& suggestion = "") {
    diags.push_back({"error", path, msg, suggestion});
}

void push_warn(std::vector<Diagnostic>& diags, const std::string& path,
               const std::string& msg, const std::string& suggestion = "") {
    diags.push_back({"warning", path, msg, suggestion});
}

float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

Color lerp_color(const Color& a, const Color& b, float t) {
    return {
        lerp(a.r, b.r, t),
        lerp(a.g, b.g, t),
        lerp(a.b, b.b, t),
        lerp(a.a, b.a, t)
    };
}

Element parse_element(const json& j, const std::string& path, double default_start,
                      double default_end, const Project& proj, std::vector<Diagnostic>& diags) {
    Element e;
    e.start = default_start;
    e.end = default_end;
    e.font = proj.default_font;

    if (!j.is_object()) {
        push_err(diags, path, "Element must be a JSON object", "Use { \"type\": \"rect\", \"x\": 0, \"y\": 0, ... }");
        return e;
    }

    if (j.contains("id") && j["id"].is_string()) e.id = j["id"].get<std::string>();

    if (!j.contains("type") || !j["type"].is_string()) {
        push_err(diags, path + ".type", "Missing or invalid element type",
                 "Valid types: rect, rounded_rect, circle, line, text, image");
        return e;
    }

    bool ok_type = false;
    e.type = parse_element_type(j["type"].get<std::string>(), &ok_type);
    if (!ok_type) {
        push_err(diags, path + ".type", "Unknown element type: '" + j["type"].get<std::string>() + "'",
                 "Valid types: rect, rounded_rect, circle, line, text, image");
    }

    if (j.contains("start") && j["start"].is_number()) e.start = j["start"].get<double>();
    if (j.contains("end") && j["end"].is_number()) e.end = j["end"].get<double>();
    else if (j.contains("duration") && j["duration"].is_number()) e.end = e.start + j["duration"].get<double>();

    if (e.end < e.start) {
        push_err(diags, path + ".end", "Element end time is before start time",
                 "Ensure end >= start");
    }

    if (j.contains("z") && j["z"].is_number_integer()) e.z = j["z"].get<int>();
    if (j.contains("layer") && j["layer"].is_number_integer()) e.z = j["layer"].get<int>();

    if (j.contains("anchor") && j["anchor"].is_string()) {
        bool ok_a = false;
        e.anchor = parse_anchor(j["anchor"].get<std::string>(), &ok_a);
        if (!ok_a) {
            push_warn(diags, path + ".anchor", "Unknown anchor value",
                      "Valid anchors: top-left, top-center, top-right, center-left, center, center-right, bottom-left, bottom-center, bottom-right");
        }
    }

    auto read_f = [&](const char* key, float& target) {
        if (j.contains(key) && j[key].is_number()) target = j[key].get<float>();
    };

    read_f("x", e.x);
    read_f("y", e.y);
    read_f("x2", e.x2);
    read_f("y2", e.y2);
    read_f("w", e.w);
    read_f("width", e.w);
    read_f("h", e.h);
    read_f("height", e.h);
    read_f("r", e.r);
    read_f("radius", e.radius);
    read_f("corner_radius", e.radius);
    read_f("stroke_width", e.stroke_width);
    read_f("opacity", e.opacity);
    read_f("rotation", e.rotation);
    read_f("scale", e.scale);
    read_f("font_size", e.font_size);
    read_f("size", e.font_size);
    read_f("line_height", e.line_height);
    read_f("max_width", e.max_width);
    read_f("gradient_angle", e.gradient_angle);

    if (e.type == ElementType::Circle && !j.contains("r") && j.contains("radius")) {
        e.r = e.radius;
    }

    auto read_color = [&](const char* key, Color& target) {
        if (j.contains(key) && j[key].is_string()) {
            bool ok_c = false;
            Color c = parse_color(j[key].get<std::string>(), &ok_c);
            if (!ok_c) {
                push_err(diags, path + "." + key, "Invalid color hex: '" + j[key].get<std::string>() + "'",
                         "Use #RGB, #RRGGBB, or #RRGGBBAA (e.g. #3B82F6)");
            } else {
                target = c;
            }
        }
    };

    read_color("color", e.color);
    read_color("fill", e.color);
    read_color("stroke_color", e.stroke_color);
    if (j.contains("color2") && j["color2"].is_string()) {
        bool ok_c = false;
        Color c = parse_color(j["color2"].get<std::string>(), &ok_c);
        if (!ok_c) {
            push_err(diags, path + ".color2", "Invalid color2 hex", "Use #RRGGBB or #RRGGBBAA");
        } else {
            e.color2 = c;
        }
    }

    if (e.type == ElementType::Text) {
        if (j.contains("text") && j["text"].is_string()) e.text = j["text"].get<std::string>();
        else if (j.contains("content") && j["content"].is_string()) e.text = j["content"].get<std::string>();
        else push_warn(diags, path + ".text", "Text element has no 'text' string");

        if (j.contains("font") && j["font"].is_string()) e.font = j["font"].get<std::string>();
        if (j.contains("align") && j["align"].is_string()) e.align = parse_align(j["align"].get<std::string>());
    }

    if (e.type == ElementType::Image) {
        if (j.contains("src") && j["src"].is_string()) e.src = j["src"].get<std::string>();
        else push_err(diags, path + ".src", "Image element missing 'src' path", "Set \"src\": \"path/to/image.png\"");

        if (!e.src.empty()) {
            std::string resolved = resolve_asset_path(proj.base_dir, e.src);
            if (!fs::exists(resolved)) {
                push_err(diags, path + ".src", "Image file not found: " + resolved,
                         "Verify the relative or absolute file path");
            }
        }
        if (j.contains("fit") && j["fit"].is_string()) e.fit = parse_fit(j["fit"].get<std::string>());
    }

    if (is_3d_type(e.type)) {
        // Sensible 3D defaults (1-unit sizes instead of 100px!)
        e.w = 1.0f; e.h = 1.0f; e.d = 1.0f; e.r = 0.6f;
        if (e.type == ElementType::Plane) { e.w = 12.0f; e.d = 12.0f; }

        if (j.contains("w") && j["w"].is_number()) e.w = j["w"].get<float>();
        if (j.contains("width") && j["width"].is_number()) e.w = j["width"].get<float>();
        if (j.contains("h") && j["h"].is_number()) e.h = j["h"].get<float>();
        if (j.contains("height") && j["height"].is_number()) e.h = j["height"].get<float>();
        if (j.contains("d") && j["d"].is_number()) e.d = j["d"].get<float>();
        if (j.contains("depth") && j["depth"].is_number()) e.d = j["depth"].get<float>();
        if (j.contains("r") && j["r"].is_number()) e.r = j["r"].get<float>();
        if (j.contains("radius") && j["radius"].is_number()) e.r = j["radius"].get<float>();
        if (j.contains("tube") && j["tube"].is_number()) e.tube = j["tube"].get<float>();
        if (j.contains("segments") && j["segments"].is_number_integer()) e.segments = j["segments"].get<int>();

        if (j.contains("size") && j["size"].is_array() && j["size"].size() >= 3) {
            e.w = j["size"][0].get<float>();
            e.h = j["size"][1].get<float>();
            e.d = j["size"][2].get<float>();
        } else if (j.contains("size") && j["size"].is_number()) {
            float s = j["size"].get<float>();
            e.w = e.h = e.d = s;
        }

        if (!read_vec3(j, "pos", e.pos)) {
            if (j.contains("x") && j["x"].is_number()) e.pos.x = j["x"].get<float>();
            if (j.contains("y") && j["y"].is_number()) e.pos.y = j["y"].get<float>();
            if (j.contains("z_pos") && j["z_pos"].is_number()) e.pos.z = j["z_pos"].get<float>();
        }
        if (!read_vec3(j, "rot", e.rot)) {
            if (j.contains("rot_x") && j["rot_x"].is_number()) e.rot.x = j["rot_x"].get<float>();
            if (j.contains("rot_y") && j["rot_y"].is_number()) e.rot.y = j["rot_y"].get<float>();
            if (j.contains("rot_z") && j["rot_z"].is_number()) e.rot.z = j["rot_z"].get<float>();
        }
        if (!read_vec3(j, "scale3", e.scale3)) {
            if (j.contains("scale") && j["scale"].is_array()) {
                read_vec3(j, "scale", e.scale3);
            } else if (j.contains("scale") && j["scale"].is_number()) {
                float s = j["scale"].get<float>();
                e.scale3 = {s, s, s};
            }
        }
        read_f("metallic", e.metallic);
        read_f("roughness", e.roughness);
        read_f("emissive_strength", e.emissive_strength);
        if (j.contains("emissive") && j["emissive"].is_string()) {
            bool ok_e = false;
            Color ec = parse_color(j["emissive"].get<std::string>(), &ok_e);
            if (ok_e) {
                e.emissive = ec;
                if (e.emissive_strength <= 0.0f) e.emissive_strength = 1.0f;
            }
        }
        if (j.contains("wireframe") && j["wireframe"].is_boolean()) {
            e.wireframe = j["wireframe"].get<bool>();
        }
        if (e.type == ElementType::Mesh) {
            if (j.contains("src") && j["src"].is_string()) e.src = j["src"].get<std::string>();
            else push_err(diags, path + ".src", "3D model element missing 'src' path",
                          "Supported formats: .glb, .gltf, .obj, .fbx");
            if (!e.src.empty()) {
                std::string resolved = resolve_asset_path(proj.base_dir, e.src);
                if (!fs::exists(resolved)) {
                    push_err(diags, path + ".src", "3D model file not found: " + resolved,
                             "Verify the relative or absolute file path (.glb, .gltf, .obj, .fbx)");
                } else {
                    std::string ext = to_lower(fs::path(resolved).extension().string());
                    if (ext != ".obj" && ext != ".glb" && ext != ".gltf" && ext != ".fbx") {
                        push_err(diags, path + ".src", "Unsupported 3D model extension: '" + ext + "'",
                                 "Use .glb, .gltf, .obj, or .fbx");
                    }
                }
            }
        }
    }

    if (j.contains("relative_keyframes") && j["relative_keyframes"].is_boolean()) {
        e.relative_keyframes = j["relative_keyframes"].get<bool>();
    }

    if (j.contains("keyframes") && j["keyframes"].is_array()) {
        const auto& kfs = j["keyframes"];
        for (size_t i = 0; i < kfs.size(); ++i) {
            const auto& kj = kfs[i];
            std::string kp = path + ".keyframes[" + std::to_string(i) + "]";
            if (!kj.is_object() || !kj.contains("t") || !kj["t"].is_number()) {
                push_err(diags, kp, "Keyframe must be an object with numeric 't'",
                         "Example: { \"t\": 1.0, \"x\": 200, \"easing\": \"ease_out\" }");
                continue;
            }
            Keyframe kf;
            kf.t = kj["t"].get<double>();
            if (kj.contains("easing") && kj["easing"].is_string()) {
                bool ok_e = false;
                kf.easing = parse_easing(kj["easing"].get<std::string>(), &ok_e);
                if (!ok_e) {
                    push_warn(diags, kp + ".easing", "Unknown easing function",
                              "Valid: linear, ease_in, ease_out, ease_in_out, ease_out_back, ease_out_bounce, step");
                }
            }
            auto opt_f = [&](const char* key, std::optional<float>& target) {
                if (kj.contains(key) && kj[key].is_number()) target = kj[key].get<float>();
            };
            opt_f("x", kf.x);
            opt_f("y", kf.y);
            opt_f("x2", kf.x2);
            opt_f("y2", kf.y2);
            opt_f("w", kf.w);
            opt_f("width", kf.w);
            opt_f("h", kf.h);
            opt_f("height", kf.h);
            opt_f("r", kf.r);
            opt_f("radius", kf.radius);
            opt_f("stroke_width", kf.stroke_width);
            opt_f("opacity", kf.opacity);
            opt_f("rotation", kf.rotation);
            opt_f("scale", kf.scale);
            opt_f("font_size", kf.font_size);
            if (kj.contains("color") && kj["color"].is_string()) {
                bool ok_c = false;
                Color c = parse_color(kj["color"].get<std::string>(), &ok_c);
                if (ok_c) kf.color = c;
            }
            if (kj.contains("color2") && kj["color2"].is_string()) {
                bool ok_c = false;
                Color c = parse_color(kj["color2"].get<std::string>(), &ok_c);
                if (ok_c) kf.color2 = c;
            }
            m3d::Vec3 tmp3;
            if (read_vec3(kj, "pos", tmp3)) kf.pos = tmp3;
            if (read_vec3(kj, "rot", tmp3)) kf.rot = tmp3;
            if (read_vec3(kj, "scale3", tmp3)) kf.scale3 = tmp3;
            else if (kj.contains("scale") && kj["scale"].is_array() && read_vec3(kj, "scale", tmp3)) kf.scale3 = tmp3;
            opt_f("metallic", kf.metallic);
            opt_f("roughness", kf.roughness);
            opt_f("emissive_strength", kf.emissive_strength);
            e.keyframes.push_back(kf);
        }
        std::sort(e.keyframes.begin(), e.keyframes.end(), [](const Keyframe& a, const Keyframe& b) {
            return a.t < b.t;
        });
    }

    return e;
}

} // namespace

Color parse_color(const std::string& hex, bool* ok) {
    if (ok) *ok = false;
    std::string s = hex;
    if (!s.empty() && s[0] == '#') s = s.substr(1);
    if (s.size() == 3 || s.size() == 4) {
        std::string expanded;
        for (char c : s) { expanded.push_back(c); expanded.push_back(c); }
        s = expanded;
    }
    if (s.size() != 6 && s.size() != 8) return {1.0f, 1.0f, 1.0f, 1.0f};
    int vals[8] = {};
    for (size_t i = 0; i < s.size(); ++i) {
        vals[i] = hex_digit(s[i]);
        if (vals[i] < 0) return {1.0f, 1.0f, 1.0f, 1.0f};
    }
    Color c;
    c.r = static_cast<float>(vals[0] * 16 + vals[1]) / 255.0f;
    c.g = static_cast<float>(vals[2] * 16 + vals[3]) / 255.0f;
    c.b = static_cast<float>(vals[4] * 16 + vals[5]) / 255.0f;
    c.a = (s.size() == 8) ? static_cast<float>(vals[6] * 16 + vals[7]) / 255.0f : 1.0f;
    if (ok) *ok = true;
    return c;
}

float apply_easing(Easing e, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (e) {
        case Easing::Linear:
            return t;
        case Easing::EaseIn:
            return t * t * t;
        case Easing::EaseOut: {
            float u = 1.0f - t;
            return 1.0f - u * u * u;
        }
        case Easing::EaseInOut:
            return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
        case Easing::EaseOutBack: {
            const float c1 = 1.70158f;
            const float c3 = c1 + 1.0f;
            float u = t - 1.0f;
            return 1.0f + c3 * u * u * u + c1 * u * u;
        }
        case Easing::EaseOutBounce: {
            const float n1 = 7.5625f;
            const float d1 = 2.75f;
            if (t < 1.0f / d1) return n1 * t * t;
            if (t < 2.0f / d1) { t -= 1.5f / d1; return n1 * t * t + 0.75f; }
            if (t < 2.5f / d1) { t -= 2.25f / d1; return n1 * t * t + 0.9375f; }
            t -= 2.625f / d1;
            return n1 * t * t + 0.984375f;
        }
        case Easing::Step:
            return (t < 1.0f) ? 0.0f : 1.0f;
    }
    return t;
}

std::string resolve_asset_path(const std::string& base_dir, const std::string& path) {
    fs::path p(path);
    if (p.is_absolute() || base_dir.empty()) return path;
    return (fs::path(base_dir) / p).lexically_normal().string();
}

LoadResult load_project(const std::string& file_path) {
    LoadResult res;
    res.project.source_path = file_path;

    fs::path fp(file_path);
    res.project.base_dir = fp.parent_path().string();

    if (!fs::exists(fp)) {
        push_err(res.diagnostics, file_path, "File does not exist",
                 "Create one with: vcli init " + file_path);
        return res;
    }

    std::ifstream ifs(file_path);
    if (!ifs.is_open()) {
        push_err(res.diagnostics, file_path, "Could not open file for reading");
        return res;
    }
    std::stringstream ss;
    ss << ifs.rdbuf();
    std::string cleaned = strip_json_comments(ss.str());

    json doc;
    try {
        doc = json::parse(cleaned);
    } catch (const json::parse_error& ex) {
        push_err(res.diagnostics, file_path, std::string("JSON parse error: ") + ex.what(),
                 "Check commas, quotes, and brackets. Run `vcli schema` for the full .lv specification.");
        return res;
    }

    if (!doc.is_object()) {
        push_err(res.diagnostics, "$", "Root of .lv file must be a JSON object");
        return res;
    }

    auto& p = res.project;
    if (doc.contains("title") && doc["title"].is_string()) p.title = doc["title"].get<std::string>();
    if (doc.contains("width") && doc["width"].is_number_integer()) p.width = doc["width"].get<int>();
    if (doc.contains("height") && doc["height"].is_number_integer()) p.height = doc["height"].get<int>();
    if (doc.contains("fps") && doc["fps"].is_number_integer()) p.fps = doc["fps"].get<int>();
    if (doc.contains("duration") && doc["duration"].is_number()) p.duration = doc["duration"].get<double>();
    if (doc.contains("output") && doc["output"].is_string()) p.output = doc["output"].get<std::string>();
    if (doc.contains("font") && doc["font"].is_string()) p.default_font = doc["font"].get<std::string>();

    if (p.width < 16 || p.width > 7680 || p.height < 16 || p.height > 4320) {
        push_err(res.diagnostics, "$.width/height", "Resolution out of range (16..7680 x 16..4320)");
    }
    if (p.fps < 1 || p.fps > 240) {
        push_err(res.diagnostics, "$.fps", "FPS out of range (1..240)");
    }
    if (p.duration <= 0.0 || p.duration > 36000.0) {
        push_err(res.diagnostics, "$.duration", "Duration must be > 0 seconds");
    }

    if (doc.contains("background") && doc["background"].is_string()) {
        bool ok_c = false;
        p.background = parse_color(doc["background"].get<std::string>(), &ok_c);
        if (!ok_c) push_err(res.diagnostics, "$.background", "Invalid background color hex");
    }
    if (doc.contains("background2") && doc["background2"].is_string()) {
        bool ok_c = false;
        Color c2 = parse_color(doc["background2"].get<std::string>(), &ok_c);
        if (ok_c) p.background2 = c2;
    }
    if (doc.contains("background_angle") && doc["background_angle"].is_number()) {
        p.background_angle = doc["background_angle"].get<float>();
    }

    // Parse flat elements array
    if (doc.contains("elements")) {
        if (!doc["elements"].is_array()) {
            push_err(res.diagnostics, "$.elements", "'elements' must be an array");
        } else {
            const auto& arr = doc["elements"];
            for (size_t i = 0; i < arr.size(); ++i) {
                p.elements.push_back(parse_element(
                    arr[i], "$.elements[" + std::to_string(i) + "]",
                    0.0, p.duration, p, res.diagnostics));
            }
        }
    }

    // Parse optional sequential scenes array (auto-calculates start/end times!)
    if (doc.contains("scenes") && doc["scenes"].is_array()) {
        double cursor = 0.0;
        const auto& scenes = doc["scenes"];
        for (size_t si = 0; si < scenes.size(); ++si) {
            const auto& sj = scenes[si];
            std::string sp = "$.scenes[" + std::to_string(si) + "]";
            if (!sj.is_object()) {
                push_err(res.diagnostics, sp, "Scene must be an object");
                continue;
            }
            double s_start = sj.contains("start") && sj["start"].is_number()
                                 ? sj["start"].get<double>() : cursor;
            double s_dur = sj.contains("duration") && sj["duration"].is_number()
                               ? sj["duration"].get<double>() : 3.0;
            double s_end = sj.contains("end") && sj["end"].is_number()
                               ? sj["end"].get<double>() : (s_start + s_dur);
            cursor = std::max(cursor, s_end);

            // Optional scene background rect
            if (sj.contains("background") && sj["background"].is_string()) {
                bool ok_c = false;
                Color bg = parse_color(sj["background"].get<std::string>(), &ok_c);
                if (ok_c) {
                    Element bg_elem;
                    bg_elem.type = ElementType::Rect;
                    bg_elem.start = s_start;
                    bg_elem.end = s_end;
                    bg_elem.z = -1000;
                    bg_elem.x = 0.0f;
                    bg_elem.y = 0.0f;
                    bg_elem.w = static_cast<float>(p.width);
                    bg_elem.h = static_cast<float>(p.height);
                    bg_elem.color = bg;
                    if (sj.contains("background2") && sj["background2"].is_string()) {
                        bool ok2 = false;
                        Color bg2 = parse_color(sj["background2"].get<std::string>(), &ok2);
                        if (ok2) bg_elem.color2 = bg2;
                    }
                    if (sj.contains("background_angle") && sj["background_angle"].is_number()) {
                        bg_elem.gradient_angle = sj["background_angle"].get<float>();
                    }
                    p.elements.push_back(bg_elem);
                }
            }

            if (sj.contains("elements") && sj["elements"].is_array()) {
                const auto& els = sj["elements"];
                for (size_t ei = 0; ei < els.size(); ++ei) {
                    Element e = parse_element(
                        els[ei], sp + ".elements[" + std::to_string(ei) + "]",
                        s_start, s_end, p, res.diagnostics);
                    // Scene-relative offsets if element didn't specify start/end
                    if (!els[ei].contains("start") && els[ei].contains("delay") && els[ei]["delay"].is_number()) {
                        e.start = s_start + els[ei]["delay"].get<double>();
                    }
                    p.elements.push_back(e);
                }
            }
        }
        if (!doc.contains("duration") && cursor > 0.0) {
            p.duration = cursor;
        }
    }

    // Parse audio tracks
    if (doc.contains("audio") && doc["audio"].is_array()) {
        const auto& arr = doc["audio"];
        for (size_t i = 0; i < arr.size(); ++i) {
            const auto& aj = arr[i];
            std::string ap = "$.audio[" + std::to_string(i) + "]";
            if (!aj.is_object() || !aj.contains("src") || !aj["src"].is_string()) {
                push_err(res.diagnostics, ap, "Audio track must have string 'src'");
                continue;
            }
            AudioTrack at;
            at.src = aj["src"].get<std::string>();
            std::string resolved = resolve_asset_path(p.base_dir, at.src);
            if (!fs::exists(resolved)) {
                push_err(res.diagnostics, ap + ".src", "Audio file not found: " + resolved);
            }
            if (aj.contains("start") && aj["start"].is_number()) at.start = aj["start"].get<double>();
            if (aj.contains("volume") && aj["volume"].is_number()) at.volume = aj["volume"].get<float>();
            if (aj.contains("fade_in") && aj["fade_in"].is_number()) at.fade_in = aj["fade_in"].get<double>();
            if (aj.contains("fade_out") && aj["fade_out"].is_number()) at.fade_out = aj["fade_out"].get<double>();
            if (aj.contains("trim_start") && aj["trim_start"].is_number()) at.trim_start = aj["trim_start"].get<double>();
            if (aj.contains("trim_end") && aj["trim_end"].is_number()) at.trim_end = aj["trim_end"].get<double>();
            p.audio.push_back(at);
        }
    }

    // Parse optional 3D camera
    if (doc.contains("camera") && doc["camera"].is_object()) {
        const auto& cj = doc["camera"];
        read_vec3(cj, "pos", p.camera.pos);
        read_vec3(cj, "target", p.camera.target);
        read_vec3(cj, "up", p.camera.up);
        if (cj.contains("fov") && cj["fov"].is_number()) p.camera.fov = cj["fov"].get<float>();
        if (cj.contains("near") && cj["near"].is_number()) p.camera.near_plane = cj["near"].get<float>();
        if (cj.contains("far") && cj["far"].is_number()) p.camera.far_plane = cj["far"].get<float>();
        if (cj.contains("keyframes") && cj["keyframes"].is_array()) {
            for (const auto& kj : cj["keyframes"]) {
                if (!kj.is_object() || !kj.contains("t") || !kj["t"].is_number()) continue;
                CameraKeyframe ck;
                ck.t = kj["t"].get<double>();
                if (kj.contains("easing") && kj["easing"].is_string()) {
                    ck.easing = parse_easing(kj["easing"].get<std::string>());
                }
                m3d::Vec3 v;
                if (read_vec3(kj, "pos", v)) ck.pos = v;
                if (read_vec3(kj, "target", v)) ck.target = v;
                if (kj.contains("fov") && kj["fov"].is_number()) ck.fov = kj["fov"].get<float>();
                p.camera.keyframes.push_back(ck);
            }
            std::sort(p.camera.keyframes.begin(), p.camera.keyframes.end(),
                      [](const CameraKeyframe& a, const CameraKeyframe& b) { return a.t < b.t; });
        }
    }

    // Parse optional 3D lights
    if (doc.contains("ambient") && doc["ambient"].is_number()) {
        p.ambient = doc["ambient"].get<float>();
    }
    if (doc.contains("lights") && doc["lights"].is_array()) {
        for (const auto& lj : doc["lights"]) {
            if (!lj.is_object()) continue;
            Light l;
            if (lj.contains("type") && lj["type"].is_string()) {
                l.is_point = (to_lower(lj["type"].get<std::string>()) == "point");
            }
            read_vec3(lj, "pos", l.pos);
            read_vec3(lj, "dir", l.pos);
            if (lj.contains("color") && lj["color"].is_string()) {
                bool ok_c = false;
                Color c = parse_color(lj["color"].get<std::string>(), &ok_c);
                if (ok_c) l.color = c;
            }
            if (lj.contains("intensity") && lj["intensity"].is_number()) {
                l.intensity = lj["intensity"].get<float>();
            }
            p.lights.push_back(l);
        }
    } else {
        // Default 3-point studio lighting so 3D scenes look great automatically
        p.lights.push_back({false, {4.0f, 6.0f, 5.0f},  {1.0f, 0.97f, 0.93f, 1.0f}, 1.25f}); // Key
        p.lights.push_back({false, {-5.0f, 2.5f, 3.0f}, {0.45f, 0.72f, 1.0f, 1.0f}, 0.55f}); // Cool fill
        p.lights.push_back({false, {0.0f, 3.0f, -6.0f}, {0.95f, 0.55f, 1.0f, 1.0f}, 0.65f}); // Rim
    }

    // Stable sort elements by z-order
    std::stable_sort(p.elements.begin(), p.elements.end(), [](const Element& a, const Element& b) {
        return a.z < b.z;
    });

    bool has_error = false;
    for (const auto& d : res.diagnostics) {
        if (d.severity == "error") { has_error = true; break; }
    }
    res.ok = !has_error;
    return res;
}

template <typename T>
static T sample_prop(double t, const T& base_val, const std::vector<Keyframe>& kfs,
                     const std::optional<T> Keyframe::* field, bool is_color = false) {
    const Keyframe* prev = nullptr;
    const Keyframe* next = nullptr;
    for (const auto& kf : kfs) {
        if (!(kf.*field).has_value()) continue;
        if (kf.t <= t) prev = &kf;
        else if (!next) { next = &kf; break; }
    }
    if (!prev && !next) return base_val;
    if (prev && !next) return *(prev->*field);
    if (!prev && next) return *(next->*field);
    double span = next->t - prev->t;
    if (span <= 1e-6) return *(next->*field);
    float u = apply_easing(next->easing, static_cast<float>((t - prev->t) / span));
    if constexpr (std::is_same_v<T, Color>) {
        return lerp_color(*(prev->*field), *(next->*field), u);
    } else if constexpr (std::is_same_v<T, m3d::Vec3>) {
        return m3d::lerp(*(prev->*field), *(next->*field), u);
    } else {
        return lerp(*(prev->*field), *(next->*field), u);
    }
}

template <typename T, typename KF>
static T sample_kf_prop(double t, const T& base_val, const std::vector<KF>& kfs,
                        const std::optional<T> KF::* field) {
    const KF* prev = nullptr;
    const KF* next = nullptr;
    for (const auto& kf : kfs) {
        if (!(kf.*field).has_value()) continue;
        if (kf.t <= t) prev = &kf;
        else if (!next) { next = &kf; break; }
    }
    if (!prev && !next) return base_val;
    if (prev && !next) return *(prev->*field);
    if (!prev && next) return *(next->*field);
    double span = next->t - prev->t;
    if (span <= 1e-6) return *(next->*field);
    float u = apply_easing(next->easing, static_cast<float>((t - prev->t) / span));
    if constexpr (std::is_same_v<T, m3d::Vec3>) {
        return m3d::lerp(*(prev->*field), *(next->*field), u);
    } else {
        return lerp(*(prev->*field), *(next->*field), u);
    }
}

EvaluatedCamera evaluate_camera(const Camera& cam, double time_sec) {
    EvaluatedCamera out;
    out.pos = cam.pos;
    out.target = cam.target;
    out.up = cam.up;
    out.fov = cam.fov;
    out.near_plane = cam.near_plane;
    out.far_plane = cam.far_plane;
    if (cam.keyframes.empty()) return out;

    out.pos = sample_kf_prop<m3d::Vec3>(time_sec, cam.pos, cam.keyframes, &CameraKeyframe::pos);
    out.target = sample_kf_prop<m3d::Vec3>(time_sec, cam.target, cam.keyframes, &CameraKeyframe::target);
    out.fov = std::clamp(sample_kf_prop<float>(time_sec, cam.fov, cam.keyframes, &CameraKeyframe::fov), 10.0f, 120.0f);
    return out;
}

EvaluatedElement evaluate_element(const Element& elem, double time_sec) {
    EvaluatedElement out;
    out.base = &elem;
    out.x = elem.x;
    out.y = elem.y;
    out.x2 = elem.x2;
    out.y2 = elem.y2;
    out.w = elem.w;
    out.h = elem.h;
    out.r = elem.r;
    out.radius = elem.radius;
    out.stroke_width = elem.stroke_width;
    out.opacity = elem.opacity;
    out.rotation = elem.rotation;
    out.scale = elem.scale;
    out.font_size = elem.font_size;
    out.color = elem.color;
    out.color2 = elem.color2;

    out.pos = elem.pos;
    out.rot = elem.rot;
    out.scale3 = elem.scale3;
    out.metallic = elem.metallic;
    out.roughness = elem.roughness;
    out.emissive_strength = elem.emissive_strength;

    if (elem.keyframes.empty()) return out;

    double t = elem.relative_keyframes ? (time_sec - elem.start) : time_sec;

    out.x = sample_prop<float>(t, elem.x, elem.keyframes, &Keyframe::x);
    out.y = sample_prop<float>(t, elem.y, elem.keyframes, &Keyframe::y);
    out.x2 = sample_prop<float>(t, elem.x2, elem.keyframes, &Keyframe::x2);
    out.y2 = sample_prop<float>(t, elem.y2, elem.keyframes, &Keyframe::y2);
    out.w = sample_prop<float>(t, elem.w, elem.keyframes, &Keyframe::w);
    out.h = sample_prop<float>(t, elem.h, elem.keyframes, &Keyframe::h);
    out.r = sample_prop<float>(t, elem.r, elem.keyframes, &Keyframe::r);
    out.radius = sample_prop<float>(t, elem.radius, elem.keyframes, &Keyframe::radius);
    out.stroke_width = sample_prop<float>(t, elem.stroke_width, elem.keyframes, &Keyframe::stroke_width);
    out.opacity = std::clamp(sample_prop<float>(t, elem.opacity, elem.keyframes, &Keyframe::opacity), 0.0f, 1.0f);
    out.rotation = sample_prop<float>(t, elem.rotation, elem.keyframes, &Keyframe::rotation);
    out.scale = sample_prop<float>(t, elem.scale, elem.keyframes, &Keyframe::scale);
    out.font_size = std::max(4.0f, sample_prop<float>(t, elem.font_size, elem.keyframes, &Keyframe::font_size));
    out.color = sample_prop<Color>(t, elem.color, elem.keyframes, &Keyframe::color, true);
    if (elem.color2.has_value()) {
        out.color2 = sample_prop<Color>(t, *elem.color2, elem.keyframes, &Keyframe::color2, true);
    }

    out.pos = sample_prop<m3d::Vec3>(t, elem.pos, elem.keyframes, &Keyframe::pos);
    out.rot = sample_prop<m3d::Vec3>(t, elem.rot, elem.keyframes, &Keyframe::rot);
    out.scale3 = sample_prop<m3d::Vec3>(t, elem.scale3, elem.keyframes, &Keyframe::scale3);
    out.metallic = std::clamp(sample_prop<float>(t, elem.metallic, elem.keyframes, &Keyframe::metallic), 0.0f, 1.0f);
    out.roughness = std::clamp(sample_prop<float>(t, elem.roughness, elem.keyframes, &Keyframe::roughness), 0.05f, 1.0f);
    out.emissive_strength = std::max(0.0f, sample_prop<float>(t, elem.emissive_strength, elem.keyframes, &Keyframe::emissive_strength));

    return out;
}

} // namespace lv
