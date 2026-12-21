#include "font_atlas.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lv {

FontAtlas::~FontAtlas() {
    destroy();
}

void FontAtlas::destroy() {
    if (tex_id_) {
        gl::deleteTextures(1, &tex_id_);
        tex_id_ = 0;
    }
    if (font_info_) {
        delete static_cast<stbtt_fontinfo*>(font_info_);
        font_info_ = nullptr;
    }
    glyphs_.clear();
    atlas_pixels_.clear();
    font_data_.clear();
    valid_ = false;
}

std::string FontAtlas::find_system_font() {
    const std::vector<std::string> candidates = {
#if defined(_WIN32)
        "C:/Windows/Fonts/seguisb.ttf",
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "C:/Windows/Fonts/calibri.ttf",
        "C:/Windows/Fonts/consola.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
        "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/SFNS.ttf",
        "/System/Library/Fonts/Supplemental/Verdana.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
#endif
    };
    for (const auto& c : candidates) {
        if (fs::exists(c)) return c;
    }
    return "";
}

bool FontAtlas::load(const std::string& font_path, float bake_pixel_height) {
    destroy();

    std::string path = font_path.empty() ? find_system_font() : font_path;
    if (path.empty() || !fs::exists(path)) return false;

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    ifs.seekg(0, std::ios::end);
    auto size = ifs.tellg();
    if (size <= 0) return false;
    ifs.seekg(0, std::ios::beg);

    font_data_.resize(static_cast<size_t>(size));
    ifs.read(reinterpret_cast<char*>(font_data_.data()), size);

    auto* info = new stbtt_fontinfo();
    int offset = stbtt_GetFontOffsetForIndex(font_data_.data(), 0);
    if (offset < 0 || !stbtt_InitFont(info, font_data_.data(), offset)) {
        delete info;
        return false;
    }

    font_info_ = info;
    bake_size_ = bake_pixel_height;
    scale_ = stbtt_ScaleForPixelHeight(info, bake_size_);

    int a = 0, d = 0, lg = 0;
    stbtt_GetFontVMetrics(info, &a, &d, &lg);
    ascent_ = a * scale_;
    descent_ = d * scale_;
    line_gap_ = lg * scale_;

    atlas_w_ = 1024;
    atlas_h_ = 1024;
    pen_x_ = 2;
    pen_y_ = 2;
    row_h_ = 0;
    atlas_pixels_.assign(static_cast<size_t>(atlas_w_ * atlas_h_), 0);

    gl::genTextures(1, &tex_id_);
    gl::bindTexture(GL_TEXTURE_2D, tex_id_);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::pixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl::texImage2D(GL_TEXTURE_2D, 0, GL_RED, atlas_w_, atlas_h_, 0, GL_RED, GL_UNSIGNED_BYTE, atlas_pixels_.data());

    valid_ = true;

    // Pre-bake ASCII + common Latin-1 & Turkish characters
    for (uint32_t cp = 32; cp <= 126; ++cp) ensure_glyph(cp);
    const uint32_t turkish[] = {
        0x00C7, 0x00E7, // Ç ç
        0x011E, 0x011F, // Ğ ğ
        0x0130, 0x0131, // İ ı
        0x00D6, 0x00F6, // Ö ö
        0x015E, 0x015F, // Ş ş
        0x00DC, 0x00FC, // Ü ü
        0x2022, 0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x2026
    };
    for (uint32_t cp : turkish) ensure_glyph(cp);
    upload_atlas();

    return true;
}

bool FontAtlas::ensure_glyph(uint32_t codepoint) {
    if (!valid_ || !font_info_) return false;
    if (glyphs_.find(codepoint) != glyphs_.end()) return true;

    auto* info = static_cast<stbtt_fontinfo*>(font_info_);
    int glyph_idx = stbtt_FindGlyphIndex(info, static_cast<int>(codepoint));

    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(info, glyph_idx, &adv, &lsb);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(info, glyph_idx, scale_, scale_, &x0, &y0, &x1, &y1);
    int gw = x1 - x0;
    int gh = y1 - y0;

    Glyph g;
    g.advance = adv * scale_;
    g.offset_x = static_cast<float>(x0);
    g.offset_y = static_cast<float>(y0);
    g.width = static_cast<float>(gw);
    g.height = static_cast<float>(gh);

    if (gw > 0 && gh > 0) {
        if (pen_x_ + gw + 2 >= atlas_w_) {
            pen_x_ = 2;
            pen_y_ += row_h_ + 2;
            row_h_ = 0;
        }
        if (pen_y_ + gh + 2 >= atlas_h_) {
            // Double atlas height if full
            int new_h = atlas_h_ * 2;
            if (new_h <= 4096) {
                atlas_pixels_.resize(static_cast<size_t>(atlas_w_ * new_h), 0);
                // Rescale existing glyph V coordinates
                float ratio = static_cast<float>(atlas_h_) / static_cast<float>(new_h);
                for (auto& [cp, eg] : glyphs_) {
                    eg.v0 *= ratio;
                    eg.v1 *= ratio;
                }
                atlas_h_ = new_h;
                atlas_dirty_ = true;
            } else {
                // Atlas max reached, store metrics only
                glyphs_[codepoint] = g;
                return false;
            }
        }

        stbtt_MakeGlyphBitmap(
            info,
            atlas_pixels_.data() + pen_y_ * atlas_w_ + pen_x_,
            gw, gh, atlas_w_, scale_, scale_, glyph_idx);

        g.u0 = static_cast<float>(pen_x_) / static_cast<float>(atlas_w_);
        g.v0 = static_cast<float>(pen_y_) / static_cast<float>(atlas_h_);
        g.u1 = static_cast<float>(pen_x_ + gw) / static_cast<float>(atlas_w_);
        g.v1 = static_cast<float>(pen_y_ + gh) / static_cast<float>(atlas_h_);

        pen_x_ += gw + 2;
        row_h_ = std::max(row_h_, gh);
        atlas_dirty_ = true;
    }

    glyphs_[codepoint] = g;
    return true;
}

void FontAtlas::upload_atlas() {
    if (!atlas_dirty_ || !tex_id_) return;
    gl::bindTexture(GL_TEXTURE_2D, tex_id_);
    gl::pixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl::texImage2D(GL_TEXTURE_2D, 0, GL_RED, atlas_w_, atlas_h_, 0, GL_RED, GL_UNSIGNED_BYTE, atlas_pixels_.data());
    atlas_dirty_ = false;
}

const Glyph& FontAtlas::get_glyph(uint32_t codepoint) {
    ensure_glyph(codepoint);
    if (atlas_dirty_) upload_atlas();
    auto it = glyphs_.find(codepoint);
    if (it != glyphs_.end()) return it->second;
    static Glyph empty;
    return empty;
}

uint32_t FontAtlas::next_utf8(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) { ++i; return c; }
    if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint32_t cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint32_t cp = ((c & 0x0F) << 12) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return cp;
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint32_t cp = ((c & 0x07) << 18) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                      ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return cp;
    }
    ++i;
    return '?';
}

float FontAtlas::measure_line(const std::string& utf8_line, float font_size) {
    if (!valid_) return 0.0f;
    float s = font_size / bake_size_;
    float w = 0.0f;
    size_t i = 0;
    while (i < utf8_line.size()) {
        uint32_t cp = next_utf8(utf8_line, i);
        w += get_glyph(cp).advance * s;
    }
    return w;
}

std::vector<std::string> FontAtlas::wrap_text(const std::string& utf8_text, float font_size, float max_width) {
    std::vector<std::string> lines;
    std::istringstream iss(utf8_text);
    std::string raw_line;
    while (std::getline(iss, raw_line)) {
        if (!raw_line.empty() && raw_line.back() == '\r') raw_line.pop_back();
        if (max_width <= 0.0f || measure_line(raw_line, font_size) <= max_width) {
            lines.push_back(raw_line);
            continue;
        }
        std::istringstream words(raw_line);
        std::string word, current;
        while (words >> word) {
            std::string candidate = current.empty() ? word : (current + " " + word);
            if (!current.empty() && measure_line(candidate, font_size) > max_width) {
                lines.push_back(current);
                current = word;
            } else {
                current = candidate;
            }
        }
        if (!current.empty()) lines.push_back(current);
    }
    if (lines.empty()) lines.push_back("");
    return lines;
}

} // namespace lv
