#include "renderer.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

namespace lv {

namespace {

constexpr float PI = 3.14159265358979323846f;

GLuint compile_shader(GLenum type, const char* src, const char* label) {
    GLuint s = gl::createShader(type);
    gl::shaderSource(s, 1, &src, nullptr);
    gl::compileShader(s);
    GLint ok = 0;
    gl::getShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gl::getShaderInfoLog(s, sizeof(log) - 1, nullptr, log);
        std::cerr << "[vcli] Shader compile error (" << label << "): " << log << "\n";
        gl::deleteShader(s);
        return 0;
    }
    return s;
}

GLuint link_program(const char* vs_src, const char* fs_src, const char* label) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src, label);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src, label);
    if (!vs || !fs) {
        if (vs) gl::deleteShader(vs);
        if (fs) gl::deleteShader(fs);
        return 0;
    }
    GLuint p = gl::createProgram();
    gl::attachShader(p, vs);
    gl::attachShader(p, fs);
    gl::linkProgram(p);
    gl::deleteShader(vs);
    gl::deleteShader(fs);
    GLint ok = 0;
    gl::getProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gl::getProgramInfoLog(p, sizeof(log) - 1, nullptr, log);
        std::cerr << "[vcli] Shader link error (" << label << "): " << log << "\n";
        gl::deleteProgram(p);
        return 0;
    }
    return p;
}

void compute_anchor_center(Anchor anchor, float x, float y, float w, float h, float& cx, float& cy) {
    switch (anchor) {
        case Anchor::TopLeft:      cx = x + w * 0.5f; cy = y + h * 0.5f; break;
        case Anchor::TopCenter:    cx = x;            cy = y + h * 0.5f; break;
        case Anchor::TopRight:     cx = x - w * 0.5f; cy = y + h * 0.5f; break;
        case Anchor::CenterLeft:   cx = x + w * 0.5f; cy = y;            break;
        case Anchor::Center:       cx = x;            cy = y;            break;
        case Anchor::CenterRight:  cx = x - w * 0.5f; cy = y;            break;
        case Anchor::BottomLeft:   cx = x + w * 0.5f; cy = y - h * 0.5f; break;
        case Anchor::BottomCenter: cx = x;            cy = y - h * 0.5f; break;
        case Anchor::BottomRight:  cx = x - w * 0.5f; cy = y - h * 0.5f; break;
    }
}

// --- GLSL 3.30 Core Shaders ---

const char* kQuadVS = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos; // -0.5 .. 0.5
layout (location = 1) in vec2 aUV;  //  0.0 .. 1.0

uniform mat4 uProj;
uniform vec2 uCenter;
uniform vec2 uSize;
uniform float uRotation; // radians

out vec2 vUV;
out vec2 vLocal;

void main() {
    vec2 scaled = aPos * uSize;
    float c = cos(uRotation);
    float s = sin(uRotation);
    vec2 rot = vec2(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
    vec2 world = uCenter + rot;
    gl_Position = uProj * vec4(world, 0.0, 1.0);
    vUV = aUV;
    vLocal = scaled;
}
)GLSL";

// Signed Distance Field uber-shader: sharp anti-aliased rounded rects, circles, gradients & borders
const char* kShapeFS = R"GLSL(
#version 330 core
in vec2 vUV;
in vec2 vLocal;

uniform vec2 uSize;
uniform float uRadius;
uniform int uShapeKind; // 0 = rounded rect, 1 = circle/ellipse
uniform vec4 uColor1;
uniform vec4 uColor2;
uniform float uGradAngle;
uniform float uStrokeWidth;
uniform vec4 uStrokeColor;
uniform float uOpacity;

out vec4 FragColor;

float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdEllipseSimple(vec2 p, vec2 r) {
    float k0 = length(p / r);
    float k1 = length(p / (r * r));
    return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

void main() {
    vec2 halfSize = uSize * 0.5;
    float d;
    if (uShapeKind == 1) {
        d = sdEllipseSimple(vLocal, max(halfSize - 0.5, vec2(0.5)));
    } else {
        float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
        d = sdRoundedBox(vLocal, halfSize - 0.5, r);
    }

    float aa = max(fwidth(d), 0.75);
    float outerAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);

    vec2 dir = vec2(cos(uGradAngle), sin(uGradAngle));
    float t = clamp(dot(vUV - 0.5, dir) + 0.5, 0.0, 1.0);
    vec4 fillCol = mix(uColor1, uColor2, t);

    vec4 col = fillCol;
    if (uStrokeWidth > 0.0) {
        float innerEdge = -uStrokeWidth;
        float strokeMix = smoothstep(innerEdge - aa * 0.5, innerEdge + aa * 0.5, d);
        col = mix(fillCol, uStrokeColor, strokeMix);
    }

    float finalA = col.a * outerAlpha * uOpacity;
    if (finalA <= 0.001) discard;
    FragColor = vec4(col.rgb, finalA);
}
)GLSL";

const char* kImageFS = R"GLSL(
#version 330 core
in vec2 vUV;
in vec2 vLocal;

uniform sampler2D uTex;
uniform vec2 uSize;
uniform float uRadius;
uniform vec4 uUVRect; // (u0, v0, u1, v1)
uniform float uOpacity;

out vec4 FragColor;

float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    vec2 uv = mix(uUVRect.xy, uUVRect.zw, vUV);
    vec4 texCol = texture(uTex, uv);

    float mask = 1.0;
    if (uRadius > 0.0) {
        vec2 halfSize = uSize * 0.5;
        float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
        float d = sdRoundedBox(vLocal, halfSize - 0.5, r);
        float aa = max(fwidth(d), 0.75);
        mask = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
    }

    float a = texCol.a * mask * uOpacity;
    if (a <= 0.001) discard;
    FragColor = vec4(texCol.rgb, a);
}
)GLSL";

const char* kTextVS = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;

uniform mat4 uProj;
uniform vec2 uPivot;
uniform float uRotation;

out vec2 vUV;

void main() {
    vec2 d = aPos - uPivot;
    float c = cos(uRotation);
    float s = sin(uRotation);
    vec2 r = vec2(d.x * c - d.y * s, d.x * s + d.y * c) + uPivot;
    gl_Position = uProj * vec4(r, 0.0, 1.0);
    vUV = aUV;
}
)GLSL";

const char* kTextFS = R"GLSL(
#version 330 core
in vec2 vUV;

uniform sampler2D uAtlas;
uniform vec4 uColor;
uniform float uOpacity;

out vec4 FragColor;

void main() {
    float alpha = texture(uAtlas, vUV).r;
    float a = alpha * uColor.a * uOpacity;
    if (a <= 0.002) discard;
    FragColor = vec4(uColor.rgb, a);
}
)GLSL";

// --- 3D Studio Lighting Shaders ---

const char* kMesh3DVS = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;

uniform mat4 uModel;
uniform mat4 uViewProj;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;

void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = mat3(transpose(inverse(uModel))) * aNormal;
    vUV = aUV;
    gl_Position = uViewProj * wp;
}
)GLSL";

const char* kMesh3DFS = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;

uniform vec3 uCamPos;
uniform vec4 uAlbedo;
uniform float uMetallic;
uniform float uRoughness;
uniform vec3 uEmissive;
uniform float uAmbient;
uniform float uOpacity;

uniform int uLightCount;
uniform vec3 uLightPos[4];
uniform vec3 uLightColor[4];
uniform int uLightIsPoint[4]; // 0 = dir, 1 = point

out vec4 FragColor;

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uCamPos - vWorldPos);

    vec3 base = uAlbedo.rgb;
    vec3 color = base * uAmbient;

    float shininess = mix(180.0, 6.0, uRoughness * uRoughness);
    vec3 specTint = mix(vec3(0.06), base, uMetallic);
    vec3 diffScale = base * (1.0 - uMetallic * 0.72);

    for (int i = 0; i < uLightCount && i < 4; ++i) {
        vec3 L;
        float atten = 1.0;
        if (uLightIsPoint[i] == 1) {
            vec3 toL = uLightPos[i] - vWorldPos;
            float dist = length(toL);
            L = toL / max(dist, 1e-4);
            atten = 1.0 / (1.0 + 0.022 * dist + 0.0022 * dist * dist);
        } else {
            L = normalize(uLightPos[i]);
        }
        float NdotL = max(dot(N, L), 0.0);
        float wrapDiff = max((dot(N, L) + 0.35) / 1.35, 0.0);
        float diff = mix(NdotL, wrapDiff, 0.35);
        vec3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), shininess) * mix(0.55, 1.85, uMetallic + (1.0 - uRoughness) * 0.55);
        color += (diffScale * diff + specTint * spec) * uLightColor[i] * atten;
    }

    // Subtle Fresnel rim light for crisp 3D silhouettes
    float fres = pow(1.0 - max(dot(N, V), 0.0), 2.8);
    color += mix(vec3(0.22, 0.30, 0.48), base, 0.42) * fres * 0.62;

    color += uEmissive;

    // Soft ACES-ish tone curve
    color = color / (color + vec3(0.78)) * 1.18;

    float edgeFade = 1.0;
    if (uOpacity < 0.85) {
        edgeFade = pow(clamp(abs(dot(N, V)), 0.0, 1.0), 2.2);
    }
    float a = uAlbedo.a * uOpacity * edgeFade;
    if (a <= 0.002) discard;
    FragColor = vec4(clamp(color, 0.0, 1.0), a);
}
)GLSL";

} // namespace

Renderer::~Renderer() {
    destroy();
}

bool Renderer::create_shaders() {
    shape_prog_  = link_program(kQuadVS, kShapeFS, "shape");
    image_prog_  = link_program(kQuadVS, kImageFS, "image");
    text_prog_   = link_program(kTextVS, kTextFS, "text");
    mesh3d_prog_ = link_program(kMesh3DVS, kMesh3DFS, "mesh3d");
    return shape_prog_ && image_prog_ && text_prog_ && mesh3d_prog_;
}

bool Renderer::init(int width, int height) {
    width_ = width;
    height_ = height;

    if (!create_shaders()) return false;

    const float quad_verts[] = {
        // x, y, u, v
        -0.5f, -0.5f, 0.0f, 0.0f,
         0.5f, -0.5f, 1.0f, 0.0f,
         0.5f,  0.5f, 1.0f, 1.0f,

        -0.5f, -0.5f, 0.0f, 0.0f,
         0.5f,  0.5f, 1.0f, 1.0f,
        -0.5f,  0.5f, 0.0f, 1.0f,
    };

    gl::genVertexArrays(1, &quad_vao_);
    gl::genBuffers(1, &quad_vbo_);
    gl::bindVertexArray(quad_vao_);
    gl::bindBuffer(GL_ARRAY_BUFFER, quad_vbo_);
    gl::bufferData(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);
    gl::enableVertexAttribArray(0);
    gl::vertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    gl::enableVertexAttribArray(1);
    gl::vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));

    gl::genVertexArrays(1, &text_vao_);
    gl::genBuffers(1, &text_vbo_);
    gl::bindVertexArray(text_vao_);
    gl::bindBuffer(GL_ARRAY_BUFFER, text_vbo_);
    gl::bufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    gl::enableVertexAttribArray(0);
    gl::vertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    gl::enableVertexAttribArray(1);
    gl::vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    gl::bindVertexArray(0);

    gl::enable(GL_BLEND);
    gl::blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl::disable(GL_DEPTH_TEST);

    fallback_font_path_ = FontAtlas::find_system_font();
    return true;
}

void Renderer::destroy() {
    for (auto& [k, img] : images_) {
        if (img.id) gl::deleteTextures(1, &img.id);
    }
    images_.clear();
    for (auto& [k, m] : meshes_) {
        m.destroy();
    }
    meshes_.clear();
    fonts_.clear();

    if (quad_vbo_) { gl::deleteBuffers(1, &quad_vbo_); quad_vbo_ = 0; }
    if (quad_vao_) { gl::deleteVertexArrays(1, &quad_vao_); quad_vao_ = 0; }
    if (text_vbo_) { gl::deleteBuffers(1, &text_vbo_); text_vbo_ = 0; }
    if (text_vao_) { gl::deleteVertexArrays(1, &text_vao_); text_vao_ = 0; }

    if (shape_prog_)  { gl::deleteProgram(shape_prog_);  shape_prog_ = 0; }
    if (image_prog_)  { gl::deleteProgram(image_prog_);  image_prog_ = 0; }
    if (text_prog_)   { gl::deleteProgram(text_prog_);   text_prog_ = 0; }
    if (mesh3d_prog_) { gl::deleteProgram(mesh3d_prog_); mesh3d_prog_ = 0; }
}

ImageTex* Renderer::get_image(const std::string& resolved_path) {
    auto it = images_.find(resolved_path);
    if (it != images_.end()) return &it->second;

    int w = 0, h = 0, ch = 0;
    stbi_set_flip_vertically_on_load(0);
    unsigned char* pixels = stbi_load(resolved_path.c_str(), &w, &h, &ch, 4);
    if (!pixels) {
        std::cerr << "[vcli] Failed to load image: " << resolved_path << "\n";
        images_[resolved_path] = ImageTex{};
        return &images_[resolved_path];
    }

    GLuint id = 0;
    gl::genTextures(1, &id);
    gl::bindTexture(GL_TEXTURE_2D, id);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl::texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::pixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl::texImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    stbi_image_free(pixels);

    images_[resolved_path] = ImageTex{id, w, h};
    return &images_[resolved_path];
}

FontAtlas* Renderer::get_font(const std::string& resolved_path) {
    std::string key = resolved_path.empty() ? fallback_font_path_ : resolved_path;
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second.get();

    auto atlas = std::make_unique<FontAtlas>();
    if (!atlas->load(key, 64.0f)) {
        if (key != fallback_font_path_ && !fallback_font_path_.empty()) {
            std::cerr << "[vcli] Font failed (" << key << "), using system fallback.\n";
            return get_font(fallback_font_path_);
        }
        std::cerr << "[vcli] Warning: no TTF font available for text rendering.\n";
    }
    FontAtlas* ptr = atlas.get();
    fonts_[key] = std::move(atlas);
    return ptr;
}

void Renderer::preload_assets(const Project& project) {
    bool needs_default_font = false;
    for (const auto& e : project.elements) {
        if (e.type == ElementType::Image && !e.src.empty()) {
            get_image(resolve_asset_path(project.base_dir, e.src));
        } else if (e.type == ElementType::Text) {
            if (!e.font.empty()) {
                get_font(resolve_asset_path(project.base_dir, e.font));
            } else {
                needs_default_font = true;
            }
        } else if (is_3d_type(e.type)) {
            get_mesh(project, e);
        }
    }
    if (needs_default_font) {
        get_font(project.default_font.empty() ? "" : resolve_asset_path(project.base_dir, project.default_font));
    }
}

GpuMesh* Renderer::get_mesh(const Project& project, const Element& elem) {
    std::string key;
    if (elem.type == ElementType::Mesh) {
        key = "obj:" + resolve_asset_path(project.base_dir, elem.src);
    } else if (elem.type == ElementType::Box) {
        key = "box:" + std::to_string(elem.w) + "," + std::to_string(elem.h) + "," + std::to_string(elem.d);
    } else if (elem.type == ElementType::Sphere) {
        key = "sph:" + std::to_string(elem.r) + "," + std::to_string(elem.segments);
    } else if (elem.type == ElementType::Cylinder) {
        key = "cyl:" + std::to_string(elem.r) + "," + std::to_string(elem.h) + "," + std::to_string(elem.segments);
    } else if (elem.type == ElementType::Cone) {
        key = "cone:" + std::to_string(elem.r) + "," + std::to_string(elem.h) + "," + std::to_string(elem.segments);
    } else if (elem.type == ElementType::Torus) {
        key = "tor:" + std::to_string(elem.r) + "," + std::to_string(elem.tube) + "," + std::to_string(elem.segments);
    } else if (elem.type == ElementType::Plane) {
        key = "pln:" + std::to_string(elem.w) + "," + std::to_string(elem.d);
    }

    auto it = meshes_.find(key);
    if (it != meshes_.end()) return &it->second;

    MeshData md;
    switch (elem.type) {
        case ElementType::Box:      md = make_box_mesh(elem.w, elem.h, elem.d); break;
        case ElementType::Sphere:   md = make_sphere_mesh(elem.r, elem.segments, std::max(10, elem.segments * 2 / 3)); break;
        case ElementType::Cylinder: md = make_cylinder_mesh(elem.r, elem.h, elem.segments); break;
        case ElementType::Cone:     md = make_cone_mesh(elem.r, elem.h, elem.segments); break;
        case ElementType::Torus:    md = make_torus_mesh(elem.r, elem.tube, elem.segments, std::max(10, elem.segments / 2)); break;
        case ElementType::Plane:    md = make_plane_mesh(elem.w, elem.d); break;
        case ElementType::Mesh: {
            std::string resolved = resolve_asset_path(project.base_dir, elem.src);
            if (!load_model_mesh(resolved, md)) {
                std::cerr << "[vcli] Failed to load 3D model: " << resolved << "\n";
            }
            break;
        }
        default: break;
    }

    meshes_[key] = upload_mesh(md);
    return &meshes_[key];
}

void Renderer::draw_mesh3d(const Project& project, const EvaluatedCamera& cam,
                           const Element& elem, const EvaluatedElement& ev, bool flip_y) {
    GpuMesh* mesh = get_mesh(project, elem);
    if (!mesh || mesh->index_count == 0) return;

    float aspect = static_cast<float>(width_) / std::max(1.0f, static_cast<float>(height_));
    m3d::Mat4 proj = m3d::Mat4::perspective(cam.fov, aspect, cam.near_plane, cam.far_plane, flip_y);
    m3d::Mat4 view = m3d::Mat4::look_at(cam.pos, cam.target, cam.up);
    m3d::Mat4 vp = m3d::Mat4::multiply(proj, view);
    m3d::Mat4 model = m3d::Mat4::trs(ev.pos, ev.rot, ev.scale3);

    gl::useProgram(mesh3d_prog_);
    gl::uniformMatrix4fv(gl::getUniformLocation(mesh3d_prog_, "uModel"), 1, GL_FALSE, model.m);
    gl::uniformMatrix4fv(gl::getUniformLocation(mesh3d_prog_, "uViewProj"), 1, GL_FALSE, vp.m);
    gl::uniform3f(gl::getUniformLocation(mesh3d_prog_, "uCamPos"), cam.pos.x, cam.pos.y, cam.pos.z);
    gl::uniform4f(gl::getUniformLocation(mesh3d_prog_, "uAlbedo"), ev.color.r, ev.color.g, ev.color.b, ev.color.a);
    gl::uniform1f(gl::getUniformLocation(mesh3d_prog_, "uMetallic"), ev.metallic);
    gl::uniform1f(gl::getUniformLocation(mesh3d_prog_, "uRoughness"), ev.roughness);
    gl::uniform1f(gl::getUniformLocation(mesh3d_prog_, "uAmbient"), project.ambient);
    gl::uniform1f(gl::getUniformLocation(mesh3d_prog_, "uOpacity"), ev.opacity);

    Color em = elem.emissive.value_or(Color{0, 0, 0, 1});
    float es = elem.emissive.has_value() ? ev.emissive_strength : 0.0f;
    gl::uniform3f(gl::getUniformLocation(mesh3d_prog_, "uEmissive"), em.r * es, em.g * es, em.b * es);

    int lcount = std::min(4, static_cast<int>(project.lights.size()));
    gl::uniform1i(gl::getUniformLocation(mesh3d_prog_, "uLightCount"), lcount);
    for (int i = 0; i < lcount; ++i) {
        const auto& l = project.lights[i];
        std::string idx = "[" + std::to_string(i) + "]";
        gl::uniform3f(gl::getUniformLocation(mesh3d_prog_, ("uLightPos" + idx).c_str()), l.pos.x, l.pos.y, l.pos.z);
        gl::uniform3f(gl::getUniformLocation(mesh3d_prog_, ("uLightColor" + idx).c_str()),
                      l.color.r * l.intensity, l.color.g * l.intensity, l.color.b * l.intensity);
        gl::uniform1i(gl::getUniformLocation(mesh3d_prog_, ("uLightIsPoint" + idx).c_str()), l.is_point ? 1 : 0);
    }

    if (elem.wireframe) gl::polygonMode(GL_FRONT_AND_BACK, GL_LINE);
    gl::bindVertexArray(mesh->vao);
    gl::drawElements(GL_TRIANGLES, mesh->index_count, GL_UNSIGNED_INT, nullptr);
    gl::bindVertexArray(0);
    if (elem.wireframe) gl::polygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void Renderer::build_ortho(float* m, bool flip_y) const {
    // Column-major 4x4 orthographic matrix mapping (0..width, 0..height) top-left origin to NDC
    std::memset(m, 0, 16 * sizeof(float));
    float l = 0.0f, r = static_cast<float>(width_);
    float t = 0.0f, b = static_cast<float>(height_);
    if (flip_y) {
        // Flip Y for offscreen FBO so glReadPixels outputs top-to-bottom frames directly
        std::swap(t, b);
    }
    m[0]  =  2.0f / (r - l);
    m[5]  =  2.0f / (t - b);
    m[10] = -1.0f;
    m[12] = -(r + l) / (r - l);
    m[13] = -(t + b) / (t - b);
    m[15] =  1.0f;
}

void Renderer::draw_shape_sdf(float cx, float cy, float w, float h, float rotation_deg,
                              float radius, int shape_kind, const Color& c1, const Color& c2,
                              float grad_angle_deg, float stroke_w, const Color& stroke_c,
                              float opacity, bool flip_y) {
    float proj[16];
    build_ortho(proj, flip_y);

    gl::useProgram(shape_prog_);
    gl::uniformMatrix4fv(gl::getUniformLocation(shape_prog_, "uProj"), 1, GL_FALSE, proj);
    gl::uniform2f(gl::getUniformLocation(shape_prog_, "uCenter"), cx, cy);
    gl::uniform2f(gl::getUniformLocation(shape_prog_, "uSize"), w + 2.0f, h + 2.0f);
    gl::uniform1f(gl::getUniformLocation(shape_prog_, "uRotation"), rotation_deg * PI / 180.0f);
    gl::uniform1f(gl::getUniformLocation(shape_prog_, "uRadius"), radius);
    gl::uniform1i(gl::getUniformLocation(shape_prog_, "uShapeKind"), shape_kind);
    gl::uniform4f(gl::getUniformLocation(shape_prog_, "uColor1"), c1.r, c1.g, c1.b, c1.a);
    gl::uniform4f(gl::getUniformLocation(shape_prog_, "uColor2"), c2.r, c2.g, c2.b, c2.a);
    gl::uniform1f(gl::getUniformLocation(shape_prog_, "uGradAngle"), grad_angle_deg * PI / 180.0f);
    gl::uniform1f(gl::getUniformLocation(shape_prog_, "uStrokeWidth"), stroke_w);
    gl::uniform4f(gl::getUniformLocation(shape_prog_, "uStrokeColor"), stroke_c.r, stroke_c.g, stroke_c.b, stroke_c.a);
    gl::uniform1f(gl::getUniformLocation(shape_prog_, "uOpacity"), opacity);

    gl::bindVertexArray(quad_vao_);
    gl::drawArrays(GL_TRIANGLES, 0, 6);
}

void Renderer::draw_line(float x1, float y1, float x2, float y2, float thickness,
                         const Color& c, float opacity, bool flip_y) {
    float dx = x2 - x1;
    float dy = y2 - y1;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.1f) return;
    float cx = (x1 + x2) * 0.5f;
    float cy = (y1 + y2) * 0.5f;
    float angle_deg = std::atan2(dy, dx) * 180.0f / PI;
    float t = std::max(1.0f, thickness);
    draw_shape_sdf(cx, cy, len, t, angle_deg, t * 0.5f, 0, c, c, 0.0f, 0.0f, c, opacity, flip_y);
}

void Renderer::draw_image(const ImageTex& tex, float cx, float cy, float w, float h,
                          float rotation_deg, float radius, FitMode fit, float opacity, bool flip_y) {
    if (!tex.id || tex.width <= 0 || tex.height <= 0) return;

    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    float draw_w = w;
    float draw_h = h;
    float box_aspect = w / std::max(1.0f, h);
    float img_aspect = static_cast<float>(tex.width) / std::max(1.0f, static_cast<float>(tex.height));

    if (fit == FitMode::Cover) {
        if (img_aspect > box_aspect) {
            float crop = box_aspect / img_aspect;
            u0 = (1.0f - crop) * 0.5f;
            u1 = u0 + crop;
        } else {
            float crop = img_aspect / box_aspect;
            v0 = (1.0f - crop) * 0.5f;
            v1 = v0 + crop;
        }
    } else if (fit == FitMode::Contain) {
        if (img_aspect > box_aspect) {
            draw_h = w / img_aspect;
        } else {
            draw_w = h * img_aspect;
        }
    }

    float proj[16];
    build_ortho(proj, flip_y);

    gl::useProgram(image_prog_);
    gl::activeTexture(GL_TEXTURE0);
    gl::bindTexture(GL_TEXTURE_2D, tex.id);
    gl::uniform1i(gl::getUniformLocation(image_prog_, "uTex"), 0);
    gl::uniformMatrix4fv(gl::getUniformLocation(image_prog_, "uProj"), 1, GL_FALSE, proj);
    gl::uniform2f(gl::getUniformLocation(image_prog_, "uCenter"), cx, cy);
    gl::uniform2f(gl::getUniformLocation(image_prog_, "uSize"), draw_w, draw_h);
    gl::uniform1f(gl::getUniformLocation(image_prog_, "uRotation"), rotation_deg * PI / 180.0f);
    gl::uniform1f(gl::getUniformLocation(image_prog_, "uRadius"), radius);
    gl::uniform4f(gl::getUniformLocation(image_prog_, "uUVRect"), u0, v0, u1, v1);
    gl::uniform1f(gl::getUniformLocation(image_prog_, "uOpacity"), opacity);

    gl::bindVertexArray(quad_vao_);
    gl::drawArrays(GL_TRIANGLES, 0, 6);
}

void Renderer::draw_text(FontAtlas& font, const Element& elem, const EvaluatedElement& ev, bool flip_y) {
    if (!font.valid() || elem.text.empty()) return;

    float fsize = ev.font_size * ev.scale;
    float s = fsize / font.bake_size();
    float line_step = fsize * elem.line_height;

    auto lines = font.wrap_text(elem.text, fsize, elem.max_width > 0.0f ? elem.max_width * ev.scale : 0.0f);
    float max_line_w = 0.0f;
    std::vector<float> line_ws;
    line_ws.reserve(lines.size());
    for (const auto& ln : lines) {
        float lw = font.measure_line(ln, fsize);
        line_ws.push_back(lw);
        max_line_w = std::max(max_line_w, lw);
    }
    float total_h = static_cast<float>(lines.size()) * line_step;

    float start_x = ev.x;
    float start_y = ev.y;
    switch (elem.anchor) {
        case Anchor::TopLeft:      break;
        case Anchor::TopCenter:    start_x -= max_line_w * 0.5f; break;
        case Anchor::TopRight:     start_x -= max_line_w; break;
        case Anchor::CenterLeft:   start_y -= total_h * 0.5f; break;
        case Anchor::Center:       start_x -= max_line_w * 0.5f; start_y -= total_h * 0.5f; break;
        case Anchor::CenterRight:  start_x -= max_line_w; start_y -= total_h * 0.5f; break;
        case Anchor::BottomLeft:   start_y -= total_h; break;
        case Anchor::BottomCenter: start_x -= max_line_w * 0.5f; start_y -= total_h; break;
        case Anchor::BottomRight:  start_x -= max_line_w; start_y -= total_h; break;
    }

    std::vector<float> verts;
    verts.reserve(elem.text.size() * 24);

    float baseline_y = start_y + font.ascent() * s;
    for (size_t li = 0; li < lines.size(); ++li) {
        float pen_x = start_x;
        if (elem.align == Align::Center) pen_x += (max_line_w - line_ws[li]) * 0.5f;
        else if (elem.align == Align::Right) pen_x += (max_line_w - line_ws[li]);

        size_t i = 0;
        while (i < lines[li].size()) {
            uint32_t cp = FontAtlas::next_utf8(lines[li], i);
            const Glyph& g = font.get_glyph(cp);
            if (g.width > 0.0f && g.height > 0.0f) {
                float x0 = pen_x + g.offset_x * s;
                float y0 = baseline_y + g.offset_y * s;
                float x1 = x0 + g.width * s;
                float y1 = y0 + g.height * s;

                const float quad[] = {
                    x0, y0, g.u0, g.v0,
                    x1, y0, g.u1, g.v0,
                    x1, y1, g.u1, g.v1,

                    x0, y0, g.u0, g.v0,
                    x1, y1, g.u1, g.v1,
                    x0, y1, g.u0, g.v1,
                };
                verts.insert(verts.end(), std::begin(quad), std::end(quad));
            }
            pen_x += g.advance * s;
        }
        baseline_y += line_step;
    }

    if (verts.empty()) return;

    float proj[16];
    build_ortho(proj, flip_y);

    gl::useProgram(text_prog_);
    gl::activeTexture(GL_TEXTURE0);
    gl::bindTexture(GL_TEXTURE_2D, font.texture_id());
    gl::uniform1i(gl::getUniformLocation(text_prog_, "uAtlas"), 0);
    gl::uniformMatrix4fv(gl::getUniformLocation(text_prog_, "uProj"), 1, GL_FALSE, proj);
    gl::uniform2f(gl::getUniformLocation(text_prog_, "uPivot"), start_x + max_line_w * 0.5f, start_y + total_h * 0.5f);
    gl::uniform1f(gl::getUniformLocation(text_prog_, "uRotation"), ev.rotation * PI / 180.0f);
    gl::uniform4f(gl::getUniformLocation(text_prog_, "uColor"), ev.color.r, ev.color.g, ev.color.b, ev.color.a);
    gl::uniform1f(gl::getUniformLocation(text_prog_, "uOpacity"), ev.opacity);

    gl::bindVertexArray(text_vao_);
    gl::bindBuffer(GL_ARRAY_BUFFER, text_vbo_);
    gl::bufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_DYNAMIC_DRAW);
    gl::drawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 4));
}

void Renderer::render_frame(const Project& project, double time_sec, bool flip_y) {
    gl::viewport(0, 0, width_, height_);
    gl::depthMask(GL_TRUE); // Must be TRUE for glClear(GL_DEPTH_BUFFER_BIT) to clear depth buffer!
    gl::clearColor(project.background.r, project.background.g, project.background.b, project.background.a);
    gl::clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Optional project-level background gradient (drawn behind everything without depth write)
    gl::disable(GL_DEPTH_TEST);
    gl::depthMask(GL_FALSE);
    if (project.background2.has_value()) {
        draw_shape_sdf(width_ * 0.5f, height_ * 0.5f,
                       static_cast<float>(width_), static_cast<float>(height_),
                       0.0f, 0.0f, 0, project.background, *project.background2,
                       project.background_angle, 0.0f, project.background, 1.0f, flip_y);
    }

    // --- Pass 1: 3D Objects with Depth Buffer ---
    bool any_3d = false;
    for (const auto& elem : project.elements) {
        if (is_3d_type(elem.type) && time_sec >= elem.start && time_sec <= elem.end) {
            any_3d = true;
            break;
        }
    }
    if (any_3d) {
        EvaluatedCamera cam = evaluate_camera(project.camera, time_sec);
        gl::enable(GL_DEPTH_TEST);
        gl::depthFunc(GL_LESS);
        gl::depthMask(GL_TRUE);
        for (const auto& elem : project.elements) {
            if (!is_3d_type(elem.type)) continue;
            if (time_sec < elem.start || time_sec > elem.end) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;
            draw_mesh3d(project, cam, elem, ev, flip_y);
        }
        gl::disable(GL_DEPTH_TEST);
        gl::depthMask(GL_FALSE);
    }

    // --- Pass 2: 2D UI / Text / Images Overlay ---
    for (const auto& elem : project.elements) {
        if (is_3d_type(elem.type)) continue;
        if (time_sec < elem.start || time_sec > elem.end) continue;

        EvaluatedElement ev = evaluate_element(elem, time_sec);
        if (ev.opacity <= 0.001f) continue;

        switch (elem.type) {
            case ElementType::Rect:
            case ElementType::RoundedRect: {
                float w = ev.w * ev.scale;
                float h = ev.h * ev.scale;
                float cx = 0.0f, cy = 0.0f;
                compute_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                Color c2 = ev.color2.value_or(ev.color);
                draw_shape_sdf(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                               ev.color, c2, elem.gradient_angle,
                               ev.stroke_width * ev.scale, elem.stroke_color,
                               ev.opacity, flip_y);
                break;
            }
            case ElementType::Circle: {
                float d = ev.r * 2.0f * ev.scale;
                float cx = 0.0f, cy = 0.0f;
                compute_anchor_center(elem.anchor, ev.x, ev.y, d, d, cx, cy);
                Color c2 = ev.color2.value_or(ev.color);
                draw_shape_sdf(cx, cy, d, d, ev.rotation, 0.0f, 1,
                               ev.color, c2, elem.gradient_angle,
                               ev.stroke_width * ev.scale, elem.stroke_color,
                               ev.opacity, flip_y);
                break;
            }
            case ElementType::Line: {
                float sw = ev.stroke_width > 0.0f ? ev.stroke_width : 4.0f;
                draw_line(ev.x, ev.y, ev.x2, ev.y2, sw * ev.scale, ev.color, ev.opacity, flip_y);
                break;
            }
            case ElementType::Image: {
                if (elem.src.empty()) break;
                ImageTex* tex = get_image(resolve_asset_path(project.base_dir, elem.src));
                if (!tex || !tex->id) break;
                float w = ev.w * ev.scale;
                float h = ev.h * ev.scale;
                float cx = 0.0f, cy = 0.0f;
                compute_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                draw_image(*tex, cx, cy, w, h, ev.rotation, ev.radius * ev.scale,
                           elem.fit, ev.opacity, flip_y);
                break;
            }
            case ElementType::Text: {
                std::string fpath = elem.font.empty()
                                        ? (project.default_font.empty() ? "" : resolve_asset_path(project.base_dir, project.default_font))
                                        : resolve_asset_path(project.base_dir, elem.font);
                FontAtlas* font = get_font(fpath);
                if (font) draw_text(*font, elem, ev, flip_y);
                break;
            }
            default: break;
        }
    }
}

} // namespace lv
