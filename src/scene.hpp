#pragma once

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
    Image
};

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

    // Image
    std::string src;
    FitMode fit = FitMode::Cover;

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

} // namespace lv
