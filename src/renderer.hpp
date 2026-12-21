#pragma once

#include "font_atlas.hpp"
#include "gl_loader.hpp"
#include "mesh3d.hpp"
#include "scene.hpp"

#include <memory>
#include <string>
#include <unordered_map>

namespace lv {

struct ImageTex {
    GLuint id = 0;
    int width = 0;
    int height = 0;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(int width, int height);
    void destroy();
    void preload_assets(const Project& project);
    void render_frame(const Project& project, double time_sec, bool flip_y);

    int width() const { return width_; }
    int height() const { return height_; }

private:
    bool create_shaders();
    ImageTex* get_image(const std::string& resolved_path);
    FontAtlas* get_font(const std::string& resolved_path);

    void draw_shape_sdf(float cx, float cy, float w, float h, float rotation_deg,
                        float radius, int shape_kind, const Color& c1, const Color& c2,
                        float grad_angle_deg, float stroke_w, const Color& stroke_c,
                        float opacity, bool flip_y);

    void draw_line(float x1, float y1, float x2, float y2, float thickness,
                   const Color& c, float opacity, bool flip_y);

    void draw_image(const ImageTex& tex, float cx, float cy, float w, float h,
                    float rotation_deg, float radius, FitMode fit, float opacity, bool flip_y);

    void draw_text(FontAtlas& font, const Element& elem, const EvaluatedElement& ev,
                   bool flip_y);

    void draw_mesh3d(const Project& project, const EvaluatedCamera& cam,
                     const Element& elem, const EvaluatedElement& ev, bool flip_y);

    GpuMesh* get_mesh(const Project& project, const Element& elem);

    void build_ortho(float* m, bool flip_y) const;

    int width_ = 1280;
    int height_ = 720;

    GLuint quad_vao_ = 0;
    GLuint quad_vbo_ = 0;
    GLuint text_vao_ = 0;
    GLuint text_vbo_ = 0;

    GLuint shape_prog_ = 0;
    GLuint image_prog_ = 0;
    GLuint text_prog_ = 0;
    GLuint mesh3d_prog_ = 0;

    std::unordered_map<std::string, ImageTex> images_;
    std::unordered_map<std::string, std::unique_ptr<FontAtlas>> fonts_;
    std::unordered_map<std::string, GpuMesh> meshes_;
    std::string fallback_font_path_;
};

} // namespace lv
