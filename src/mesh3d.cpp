#include "mesh3d.hpp"
#include "math3d.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace lv {

void GpuMesh::destroy() {
    if (ebo) { gl::deleteBuffers(1, &ebo); ebo = 0; }
    if (vbo) { gl::deleteBuffers(1, &vbo); vbo = 0; }
    if (vao) { gl::deleteVertexArrays(1, &vao); vao = 0; }
    index_count = 0;
}

GpuMesh upload_mesh(const MeshData& data) {
    GpuMesh m;
    if (data.vertices.empty() || data.indices.empty()) return m;

    gl::genVertexArrays(1, &m.vao);
    gl::genBuffers(1, &m.vbo);
    gl::genBuffers(1, &m.ebo);

    gl::bindVertexArray(m.vao);
    gl::bindBuffer(GL_ARRAY_BUFFER, m.vbo);
    gl::bufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(Vertex3D)),
                   data.vertices.data(), GL_STATIC_DRAW);

    gl::bindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    gl::bufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint32_t)),
                   data.indices.data(), GL_STATIC_DRAW);

    // pos (0), normal (1), uv (2)
    gl::enableVertexAttribArray(0);
    gl::vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex3D), reinterpret_cast<void*>(0));
    gl::enableVertexAttribArray(1);
    gl::vertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex3D), reinterpret_cast<void*>(3 * sizeof(float)));
    gl::enableVertexAttribArray(2);
    gl::vertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex3D), reinterpret_cast<void*>(6 * sizeof(float)));

    gl::bindVertexArray(0);
    m.index_count = static_cast<GLsizei>(data.indices.size());
    return m;
}

static void add_quad(MeshData& md, const Vertex3D& a, const Vertex3D& b, const Vertex3D& c, const Vertex3D& d) {
    uint32_t base = static_cast<uint32_t>(md.vertices.size());
    md.vertices.push_back(a);
    md.vertices.push_back(b);
    md.vertices.push_back(c);
    md.vertices.push_back(d);
    md.indices.push_back(base + 0);
    md.indices.push_back(base + 1);
    md.indices.push_back(base + 2);
    md.indices.push_back(base + 0);
    md.indices.push_back(base + 2);
    md.indices.push_back(base + 3);
}

MeshData make_box_mesh(float w, float h, float d) {
    MeshData md;
    float hx = w * 0.5f, hy = h * 0.5f, hz = d * 0.5f;
    // +Z
    add_quad(md, {-hx,-hy, hz, 0,0,1, 0,0}, { hx,-hy, hz, 0,0,1, 1,0}, { hx, hy, hz, 0,0,1, 1,1}, {-hx, hy, hz, 0,0,1, 0,1});
    // -Z
    add_quad(md, { hx,-hy,-hz, 0,0,-1, 0,0}, {-hx,-hy,-hz, 0,0,-1, 1,0}, {-hx, hy,-hz, 0,0,-1, 1,1}, { hx, hy,-hz, 0,0,-1, 0,1});
    // +X
    add_quad(md, { hx,-hy, hz, 1,0,0, 0,0}, { hx,-hy,-hz, 1,0,0, 1,0}, { hx, hy,-hz, 1,0,0, 1,1}, { hx, hy, hz, 1,0,0, 0,1});
    // -X
    add_quad(md, {-hx,-hy,-hz,-1,0,0, 0,0}, {-hx,-hy, hz,-1,0,0, 1,0}, {-hx, hy, hz,-1,0,0, 1,1}, {-hx, hy,-hz,-1,0,0, 0,1});
    // +Y
    add_quad(md, {-hx, hy, hz, 0,1,0, 0,0}, { hx, hy, hz, 0,1,0, 1,0}, { hx, hy,-hz, 0,1,0, 1,1}, {-hx, hy,-hz, 0,1,0, 0,1});
    // -Y
    add_quad(md, {-hx,-hy,-hz, 0,-1,0, 0,0}, { hx,-hy,-hz, 0,-1,0, 1,0}, { hx,-hy, hz, 0,-1,0, 1,1}, {-hx,-hy, hz, 0,-1,0, 0,1});
    return md;
}

MeshData make_plane_mesh(float w, float d) {
    MeshData md;
    float hx = w * 0.5f, hz = d * 0.5f;
    add_quad(md, {-hx, 0, hz, 0,1,0, 0,0}, { hx, 0, hz, 0,1,0, 1,0}, { hx, 0,-hz, 0,1,0, 1,1}, {-hx, 0,-hz, 0,1,0, 0,1});
    return md;
}

MeshData make_sphere_mesh(float radius, int segments, int rings) {
    MeshData md;
    segments = std::max(8, segments);
    rings = std::max(6, rings);

    for (int y = 0; y <= rings; ++y) {
        float v = static_cast<float>(y) / static_cast<float>(rings);
        float phi = v * m3d::kPi;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int x = 0; x <= segments; ++x) {
            float u = static_cast<float>(x) / static_cast<float>(segments);
            float theta = u * 2.0f * m3d::kPi;
            float nx = std::cos(theta) * sp;
            float ny = cp;
            float nz = std::sin(theta) * sp;
            md.vertices.push_back({nx * radius, ny * radius, nz * radius, nx, ny, nz, u, v});
        }
    }
    int stride = segments + 1;
    for (int y = 0; y < rings; ++y) {
        for (int x = 0; x < segments; ++x) {
            uint32_t a = y * stride + x;
            uint32_t b = a + stride;
            md.indices.push_back(a);
            md.indices.push_back(a + 1);
            md.indices.push_back(b);
            md.indices.push_back(a + 1);
            md.indices.push_back(b + 1);
            md.indices.push_back(b);
        }
    }
    return md;
}

MeshData make_cylinder_mesh(float radius, float height, int segments) {
    MeshData md;
    segments = std::max(8, segments);
    float hy = height * 0.5f;

    // Side
    for (int i = 0; i <= segments; ++i) {
        float u = static_cast<float>(i) / static_cast<float>(segments);
        float theta = u * 2.0f * m3d::kPi;
        float c = std::cos(theta), s = std::sin(theta);
        md.vertices.push_back({c * radius, -hy, s * radius, c, 0, s, u, 0});
        md.vertices.push_back({c * radius,  hy, s * radius, c, 0, s, u, 1});
    }
    for (int i = 0; i < segments; ++i) {
        uint32_t a = i * 2;
        md.indices.push_back(a);
        md.indices.push_back(a + 1);
        md.indices.push_back(a + 2);
        md.indices.push_back(a + 1);
        md.indices.push_back(a + 3);
        md.indices.push_back(a + 2);
    }

    // Top cap
    uint32_t top_center = static_cast<uint32_t>(md.vertices.size());
    md.vertices.push_back({0, hy, 0, 0, 1, 0, 0.5f, 0.5f});
    for (int i = 0; i <= segments; ++i) {
        float theta = (static_cast<float>(i) / segments) * 2.0f * m3d::kPi;
        float c = std::cos(theta), s = std::sin(theta);
        md.vertices.push_back({c * radius, hy, s * radius, 0, 1, 0, 0.5f + c * 0.5f, 0.5f + s * 0.5f});
    }
    for (int i = 0; i < segments; ++i) {
        md.indices.push_back(top_center);
        md.indices.push_back(top_center + 2 + i);
        md.indices.push_back(top_center + 1 + i);
    }

    // Bottom cap
    uint32_t bot_center = static_cast<uint32_t>(md.vertices.size());
    md.vertices.push_back({0, -hy, 0, 0, -1, 0, 0.5f, 0.5f});
    for (int i = 0; i <= segments; ++i) {
        float theta = (static_cast<float>(i) / segments) * 2.0f * m3d::kPi;
        float c = std::cos(theta), s = std::sin(theta);
        md.vertices.push_back({c * radius, -hy, s * radius, 0, -1, 0, 0.5f + c * 0.5f, 0.5f + s * 0.5f});
    }
    for (int i = 0; i < segments; ++i) {
        md.indices.push_back(bot_center);
        md.indices.push_back(bot_center + 1 + i);
        md.indices.push_back(bot_center + 2 + i);
    }
    return md;
}

MeshData make_cone_mesh(float radius, float height, int segments) {
    MeshData md;
    segments = std::max(8, segments);
    float hy = height * 0.5f;
    float slope = radius / std::max(1e-4f, height);

    for (int i = 0; i < segments; ++i) {
        float t0 = (static_cast<float>(i) / segments) * 2.0f * m3d::kPi;
        float t1 = (static_cast<float>(i + 1) / segments) * 2.0f * m3d::kPi;
        float tm = 0.5f * (t0 + t1);
        m3d::Vec3 n0 = m3d::normalize({std::cos(t0), slope, std::sin(t0)});
        m3d::Vec3 n1 = m3d::normalize({std::cos(t1), slope, std::sin(t1)});
        m3d::Vec3 nm = m3d::normalize({std::cos(tm), slope, std::sin(tm)});

        uint32_t base = static_cast<uint32_t>(md.vertices.size());
        md.vertices.push_back({0, hy, 0, nm.x, nm.y, nm.z, 0.5f, 1.0f});
        md.vertices.push_back({std::cos(t1) * radius, -hy, std::sin(t1) * radius, n1.x, n1.y, n1.z, 1.0f, 0.0f});
        md.vertices.push_back({std::cos(t0) * radius, -hy, std::sin(t0) * radius, n0.x, n0.y, n0.z, 0.0f, 0.0f});
        md.indices.push_back(base);
        md.indices.push_back(base + 1);
        md.indices.push_back(base + 2);
    }

    uint32_t bot_center = static_cast<uint32_t>(md.vertices.size());
    md.vertices.push_back({0, -hy, 0, 0, -1, 0, 0.5f, 0.5f});
    for (int i = 0; i <= segments; ++i) {
        float theta = (static_cast<float>(i) / segments) * 2.0f * m3d::kPi;
        md.vertices.push_back({std::cos(theta) * radius, -hy, std::sin(theta) * radius, 0, -1, 0, 0.5f, 0.5f});
    }
    for (int i = 0; i < segments; ++i) {
        md.indices.push_back(bot_center);
        md.indices.push_back(bot_center + 1 + i);
        md.indices.push_back(bot_center + 2 + i);
    }
    return md;
}

MeshData make_torus_mesh(float major_r, float minor_r, int major_seg, int minor_seg) {
    MeshData md;
    major_seg = std::max(12, major_seg);
    minor_seg = std::max(8, minor_seg);

    for (int i = 0; i <= major_seg; ++i) {
        float u = static_cast<float>(i) / major_seg;
        float theta = u * 2.0f * m3d::kPi;
        float ct = std::cos(theta), st = std::sin(theta);

        for (int j = 0; j <= minor_seg; ++j) {
            float v = static_cast<float>(j) / minor_seg;
            float phi = v * 2.0f * m3d::kPi;
            float cp = std::cos(phi), sp = std::sin(phi);

            float nx = ct * cp;
            float ny = sp;
            float nz = st * cp;
            float px = (major_r + minor_r * cp) * ct;
            float py = minor_r * sp;
            float pz = (major_r + minor_r * cp) * st;
            md.vertices.push_back({px, py, pz, nx, ny, nz, u, v});
        }
    }
    int stride = minor_seg + 1;
    for (int i = 0; i < major_seg; ++i) {
        for (int j = 0; j < minor_seg; ++j) {
            uint32_t a = i * stride + j;
            uint32_t b = a + stride;
            md.indices.push_back(a);
            md.indices.push_back(b);
            md.indices.push_back(a + 1);
            md.indices.push_back(a + 1);
            md.indices.push_back(b);
            md.indices.push_back(b + 1);
        }
    }
    return md;
}

bool load_obj_mesh(const std::string& path, MeshData& out) {
    out.vertices.clear();
    out.indices.clear();

    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;

    std::vector<m3d::Vec3> positions;
    std::vector<m3d::Vec3> normals;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string tag;
        iss >> tag;
        if (tag == "v") {
            m3d::Vec3 p;
            iss >> p.x >> p.y >> p.z;
            positions.push_back(p);
        } else if (tag == "vn") {
            m3d::Vec3 n;
            iss >> n.x >> n.y >> n.z;
            normals.push_back(m3d::normalize(n));
        } else if (tag == "f") {
            std::vector<std::pair<int, int>> face;
            std::string tok;
            while (iss >> tok) {
                int vi = 0, ni = 0;
                size_t s1 = tok.find('/');
                if (s1 == std::string::npos) {
                    vi = std::stoi(tok);
                } else {
                    vi = std::stoi(tok.substr(0, s1));
                    size_t s2 = tok.find('/', s1 + 1);
                    if (s2 != std::string::npos && s2 + 1 < tok.size()) {
                        ni = std::stoi(tok.substr(s2 + 1));
                    }
                }
                if (vi < 0) vi = static_cast<int>(positions.size()) + 1 + vi;
                if (ni < 0) ni = static_cast<int>(normals.size()) + 1 + ni;
                face.push_back({vi - 1, ni - 1});
            }
            if (face.size() < 3) continue;
            for (size_t i = 1; i + 1 < face.size(); ++i) {
                const auto& f0 = face[0];
                const auto& f1 = face[i];
                const auto& f2 = face[i + 1];
                if (f0.first < 0 || f0.first >= static_cast<int>(positions.size()) ||
                    f1.first < 0 || f1.first >= static_cast<int>(positions.size()) ||
                    f2.first < 0 || f2.first >= static_cast<int>(positions.size())) {
                    continue;
                }
                m3d::Vec3 p0 = positions[f0.first];
                m3d::Vec3 p1 = positions[f1.first];
                m3d::Vec3 p2 = positions[f2.first];
                m3d::Vec3 fn = m3d::normalize(m3d::cross(p1 - p0, p2 - p0));

                auto get_n = [&](int idx) -> m3d::Vec3 {
                    return (idx >= 0 && idx < static_cast<int>(normals.size())) ? normals[idx] : fn;
                };
                m3d::Vec3 n0 = get_n(f0.second);
                m3d::Vec3 n1 = get_n(f1.second);
                m3d::Vec3 n2 = get_n(f2.second);

                uint32_t base = static_cast<uint32_t>(out.vertices.size());
                out.vertices.push_back({p0.x, p0.y, p0.z, n0.x, n0.y, n0.z, 0, 0});
                out.vertices.push_back({p1.x, p1.y, p1.z, n1.x, n1.y, n1.z, 1, 0});
                out.vertices.push_back({p2.x, p2.y, p2.z, n2.x, n2.y, n2.z, 0.5f, 1});
                out.indices.push_back(base);
                out.indices.push_back(base + 1);
                out.indices.push_back(base + 2);
            }
        }
    }
    return !out.indices.empty();
}

} // namespace lv
