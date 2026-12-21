#pragma once

#include "math3d.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lv {

struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

enum class Easing {
    Linear,
    EaseIn,
    EaseOut,
    EaseInOut,
    EaseOutBack,
    EaseOutBounce,
    Step
};

enum class ElementType {
    Rect,
    RoundedRect,
    Circle,
    Line,
    Text,
    Image,
    // 3D primitives & Wavefront OBJ mesh
    Box,
    Sphere,
    Cylinder,
    Cone,
    Torus,
    Plane,
    Mesh
};

inline bool is_3d_type(ElementType t) {
    return t == ElementType::Box || t == ElementType::Sphere ||
           t == ElementType::Cylinder || t == ElementType::Cone ||
           t == ElementType::Torus || t == ElementType::Plane ||
           t == ElementType::Mesh;
}

enum class Anchor {
    TopLeft,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight
};

enum class Align {
    Left,
    Center,
    Right
};

enum class FitMode {
    Cover,
    Contain,
    Stretch
};

struct Keyframe {
    double t = 0.0; // seconds (relative to video start, or element start if relative_keyframes=true)
    Easing easing = Easing::Linear;

    std::optional<float> x;
    std::optional<float> y;
    std::optional<float> x2;
    std::optional<float> y2;
    std::optional<float> w;
    std::optional<float> h;
    std::optional<float> r;
    std::optional<float> radius;
    std::optional<float> stroke_width;
    std::optional<float> opacity;
    std::optional<float> rotation; // degrees
    std::optional<float> scale;
    std::optional<float> font_size;
    std::optional<Color> color;
    std::optional<Color> color2;

    // 3D keyframe properties
    std::optional<m3d::Vec3> pos;
    std::optional<m3d::Vec3> rot;
    std::optional<m3d::Vec3> scale3;
    std::optional<float> metallic;
    std::optional<float> roughness;
    std::optional<float> emissive_strength;
};

struct Element {
    std::string id;
    ElementType type = ElementType::Rect;
    double start = 0.0;
    double end = 0.0;
    int z = 0;
    Anchor anchor = Anchor::TopLeft;

    // Geometry
    float x = 0.0f;
    float y = 0.0f;
    float x2 = 100.0f;
    float y2 = 100.0f;
    float w = 100.0f;
    float h = 100.0f;
    float r = 50.0f;
    float radius = 0.0f; // corner radius for rounded_rect / rect / image
    float stroke_width = 0.0f;
    float opacity = 1.0f;
    float rotation = 0.0f; // degrees
    float scale = 1.0f;

    // Colors
    Color color{1.0f, 1.0f, 1.0f, 1.0f};
    std::optional<Color> color2; // optional gradient end color
    float gradient_angle = 0.0f; // degrees
    Color stroke_color{1.0f, 1.0f, 1.0f, 1.0f};

    // Text
    std::string text;
    std::string font;
    float font_size = 48.0f;
    Align align = Align::Left;
    float line_height = 1.25f;
    float max_width = 0.0f; // 0 = no auto-wrap

    // Image / Mesh (.obj)
    std::string src;
    FitMode fit = FitMode::Cover;

    // 3D transform & material
    m3d::Vec3 pos{0.0f, 0.0f, 0.0f};
    m3d::Vec3 rot{0.0f, 0.0f, 0.0f};      // degrees (rx, ry, rz)
    m3d::Vec3 scale3{1.0f, 1.0f, 1.0f};
    float d = 1.0f;                       // depth for box/plane
    float tube = 0.22f;                   // minor radius for torus
    int segments = 32;
    float metallic = 0.15f;
    float roughness = 0.45f;
    std::optional<Color> emissive;
    float emissive_strength = 0.0f;
    bool wireframe = false;

    // Keyframes
    bool relative_keyframes = false;
    std::vector<Keyframe> keyframes;
};

struct EvaluatedElement {
    const Element* base = nullptr;
    float x = 0.0f;
    float y = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float r = 0.0f;
    float radius = 0.0f;
    float stroke_width = 0.0f;
    float opacity = 1.0f;
    float rotation = 0.0f;
    float scale = 1.0f;
    float font_size = 48.0f;
    Color color;
    std::optional<Color> color2;

    // 3D
    m3d::Vec3 pos;
    m3d::Vec3 rot;
    m3d::Vec3 scale3{1.0f, 1.0f, 1.0f};
    float metallic = 0.15f;
    float roughness = 0.45f;
    float emissive_strength = 0.0f;
};

struct CameraKeyframe {
    double t = 0.0;
    Easing easing = Easing::Linear;
    std::optional<m3d::Vec3> pos;
    std::optional<m3d::Vec3> target;
    std::optional<float> fov;
};

struct Camera {
    m3d::Vec3 pos{0.0f, 2.2f, 7.0f};
    m3d::Vec3 target{0.0f, 0.0f, 0.0f};
    m3d::Vec3 up{0.0f, 1.0f, 0.0f};
    float fov = 45.0f;
    float near_plane = 0.1f;
    float far_plane = 200.0f;
    std::vector<CameraKeyframe> keyframes;
};

struct EvaluatedCamera {
    m3d::Vec3 pos;
    m3d::Vec3 target;
    m3d::Vec3 up;
    float fov = 45.0f;
    float near_plane = 0.1f;
    float far_plane = 200.0f;
};

struct Light {
    bool is_point = false; // false = directional, true = point
    m3d::Vec3 pos{4.0f, 6.0f, 5.0f}; // direction vector when directional
    Color color{1.0f, 0.98f, 0.95f, 1.0f};
    float intensity = 1.0f;
};

struct AudioTrack {
    std::string src;
    double start = 0.0;
    float volume = 1.0f;
    double fade_in = 0.0;
    double fade_out = 0.0;
    double trim_start = 0.0;
    std::optional<double> trim_end;
};

struct Project {
    std::string source_path;
    std::string base_dir;

    std::string title = "Untitled";
    int width = 1280;
    int height = 720;
    int fps = 30;
    double duration = 5.0;
    Color background{0.06f, 0.07f, 0.10f, 1.0f};
    std::optional<Color> background2;
    float background_angle = 135.0f;
    std::string default_font;
    std::string output;

    std::vector<Element> elements;
    std::vector<AudioTrack> audio;

    // 3D scene settings
    Camera camera;
    std::vector<Light> lights;
    float ambient = 0.22f;
};

struct Diagnostic {
    std::string severity; // "error" | "warning"
    std::string path;
    std::string message;
    std::string suggestion;
};

struct LoadResult {
    bool ok = false;
    Project project;
    std::vector<Diagnostic> diagnostics;
};

Color parse_color(const std::string& hex, bool* ok = nullptr);
float apply_easing(Easing e, float t);
std::string resolve_asset_path(const std::string& base_dir, const std::string& path);

LoadResult load_project(const std::string& file_path);
EvaluatedElement evaluate_element(const Element& elem, double time_sec);
EvaluatedCamera evaluate_camera(const Camera& cam, double time_sec);

} // namespace lv
