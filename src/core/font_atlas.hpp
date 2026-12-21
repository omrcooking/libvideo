#pragma once

#include "gl_loader.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace lv {

struct Glyph {
    float u0 = 0.0f, v0 = 0.0f;
    float u1 = 0.0f, v1 = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float advance = 0.0f;
};

class FontAtlas {
public:
    FontAtlas() = default;
    ~FontAtlas();

    FontAtlas(const FontAtlas&) = delete;
    FontAtlas& operator=(const FontAtlas&) = delete;

    bool load(const std::string& font_path, float bake_pixel_height = 64.0f);
    void destroy();

    const Glyph& get_glyph(uint32_t codepoint);
    float measure_line(const std::string& utf8_line, float font_size);
    std::vector<std::string> wrap_text(const std::string& utf8_text, float font_size, float max_width);

    GLuint texture_id() const { return tex_id_; }
    float bake_size() const { return bake_size_; }
    float ascent() const { return ascent_; }
    float descent() const { return descent_; }
    float line_gap() const { return line_gap_; }
    bool valid() const { return valid_; }

    static std::string find_system_font();
    static uint32_t next_utf8(const std::string& s, size_t& i);

private:
    bool ensure_glyph(uint32_t codepoint);
    void upload_atlas();

    bool valid_ = false;
    float bake_size_ = 64.0f;
    float scale_ = 1.0f;
    float ascent_ = 0.0f;
    float descent_ = 0.0f;
    float line_gap_ = 0.0f;

    std::vector<unsigned char> font_data_;
    void* font_info_ = nullptr; // stbtt_fontinfo*

    int atlas_w_ = 1024;
    int atlas_h_ = 1024;
    int pen_x_ = 2;
    int pen_y_ = 2;
    int row_h_ = 0;
    std::vector<unsigned char> atlas_pixels_;
    bool atlas_dirty_ = false;

    GLuint tex_id_ = 0;
    std::unordered_map<uint32_t, Glyph> glyphs_;
};

} // namespace lv
