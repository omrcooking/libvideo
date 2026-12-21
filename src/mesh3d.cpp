#include "mesh3d.hpp"
#include "math3d.hpp"

#define CGLTF_IMPLEMENTATION
#include "../third_party/cgltf.h"
#include "../third_party/ufbx.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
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

static m3d::Vec3 xform_point(const float m[16], const m3d::Vec3& p) {
    return {
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
    };
}

static m3d::Vec3 xform_dir(const float m[16], const m3d::Vec3& v) {
    return m3d::normalize({
        m[0] * v.x + m[4] * v.y + m[8]  * v.z,
        m[1] * v.x + m[5] * v.y + m[9]  * v.z,
        m[2] * v.x + m[6] * v.y + m[10] * v.z
    });
}

bool load_gltf_mesh(const std::string& path, MeshData& out) {
    out.vertices.clear();
    out.indices.clear();

    cgltf_options opts = {};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&opts, path.c_str(), &data) != cgltf_result_success) {
        return false;
    }
    if (cgltf_load_buffers(&opts, data, path.c_str()) != cgltf_result_success) {
        cgltf_free(data);
        return false;
    }

    for (cgltf_size ni = 0; ni < data->nodes_count; ++ni) {
        const cgltf_node* node = &data->nodes[ni];
        if (!node->mesh) continue;

        cgltf_float world[16];
        cgltf_node_transform_world(node, world);

        const cgltf_mesh* mesh = node->mesh;
        for (cgltf_size pi = 0; pi < mesh->primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh->primitives[pi];
            if (prim.type != cgltf_primitive_type_triangles) continue;

            const cgltf_accessor* pos_acc = nullptr;
            const cgltf_accessor* norm_acc = nullptr;
            const cgltf_accessor* uv_acc = nullptr;

            for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
                const auto& attr = prim.attributes[ai];
                if (attr.type == cgltf_attribute_type_position) pos_acc = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) norm_acc = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uv_acc = attr.data;
            }
            if (!pos_acc) continue;

            uint32_t base = static_cast<uint32_t>(out.vertices.size());
            cgltf_size vcount = pos_acc->count;
            for (cgltf_size vi = 0; vi < vcount; ++vi) {
                float p[3] = {0, 0, 0};
                float n[3] = {0, 1, 0};
                float uv[2] = {0, 0};
                cgltf_accessor_read_float(pos_acc, vi, p, 3);
                if (norm_acc) cgltf_accessor_read_float(norm_acc, vi, n, 3);
                if (uv_acc) cgltf_accessor_read_float(uv_acc, vi, uv, 2);

                m3d::Vec3 wp = xform_point(world, {p[0], p[1], p[2]});
                m3d::Vec3 wn = norm_acc ? xform_dir(world, {n[0], n[1], n[2]}) : m3d::Vec3{0, 1, 0};
                out.vertices.push_back({wp.x, wp.y, wp.z, wn.x, wn.y, wn.z, uv[0], uv[1]});
            }

            if (prim.indices) {
                for (cgltf_size ii = 0; ii < prim.indices->count; ++ii) {
                    out.indices.push_back(base + static_cast<uint32_t>(cgltf_accessor_read_index(prim.indices, ii)));
                }
            } else {
                for (cgltf_size vi = 0; vi < vcount; ++vi) {
                    out.indices.push_back(base + static_cast<uint32_t>(vi));
                }
            }

            // Compute flat face normals if the GLB/GLTF primitive didn't include normals
            if (!norm_acc) {
                for (size_t ii = base; ii + 2 < out.indices.size(); ii += 3) {
                    auto& v0 = out.vertices[out.indices[ii]];
                    auto& v1 = out.vertices[out.indices[ii + 1]];
                    auto& v2 = out.vertices[out.indices[ii + 2]];
                    m3d::Vec3 p0{v0.px, v0.py, v0.pz};
                    m3d::Vec3 p1{v1.px, v1.py, v1.pz};
                    m3d::Vec3 p2{v2.px, v2.py, v2.pz};
                    m3d::Vec3 fn = m3d::normalize(m3d::cross(p1 - p0, p2 - p0));
                    v0.nx = v1.nx = v2.nx = fn.x;
                    v0.ny = v1.ny = v2.ny = fn.y;
                    v0.nz = v1.nz = v2.nz = fn.z;
                }
            }
        }
    }

    cgltf_free(data);
    return !out.indices.empty();
}

bool load_fbx_mesh(const std::string& path, MeshData& out) {
    out.vertices.clear();
    out.indices.clear();

    ufbx_load_opts opts = {};
    opts.target_axes = ufbx_axes_right_handed_y_up;
    opts.generate_missing_normals = true;

    ufbx_error error;
    ufbx_scene* scene = ufbx_load_file(path.c_str(), &opts, &error);
    if (!scene) {
        std::cerr << "[vcli] FBX load error: " << error.description.data << "\n";
        return false;
    }

    std::vector<uint32_t> tri_indices;
    for (size_t ni = 0; ni < scene->nodes.count; ++ni) {
        const ufbx_node* node = scene->nodes.data[ni];
        if (node->is_root || !node->mesh) continue;

        const ufbx_mesh* mesh = node->mesh;
        const ufbx_matrix geom_to_world = node->geometry_to_world;
        const ufbx_matrix normal_to_world = ufbx_matrix_for_normals(&geom_to_world);

        for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
            ufbx_face face = mesh->faces.data[fi];
            if (face.num_indices < 3) continue;
            size_t num_tris = face.num_indices - 2;
            tri_indices.resize(num_tris * 3);
            size_t written = ufbx_triangulate_face(tri_indices.data(), tri_indices.size(), mesh, face);

            for (size_t ti = 0; ti < written * 3; ++ti) {
                uint32_t idx = tri_indices[ti];
                ufbx_vec3 lp = ufbx_get_vertex_vec3(&mesh->vertex_position, idx);
                ufbx_vec3 wp = ufbx_transform_position(&geom_to_world, lp);

                ufbx_vec3 wn = {0, 1, 0};
                if (mesh->vertex_normal.exists) {
                    ufbx_vec3 ln = ufbx_get_vertex_vec3(&mesh->vertex_normal, idx);
                    wn = ufbx_transform_direction(&normal_to_world, ln);
                }
                ufbx_vec2 uv = {0, 0};
                if (mesh->vertex_uv.exists) {
                    uv = ufbx_get_vertex_vec2(&mesh->vertex_uv, idx);
                }

                uint32_t v_idx = static_cast<uint32_t>(out.vertices.size());
                out.vertices.push_back({
                    static_cast<float>(wp.x), static_cast<float>(wp.y), static_cast<float>(wp.z),
                    static_cast<float>(wn.x), static_cast<float>(wn.y), static_cast<float>(wn.z),
                    static_cast<float>(uv.x), static_cast<float>(uv.y)
                });
                out.indices.push_back(v_idx);
            }
        }
    }

    ufbx_free_scene(scene);
    return !out.indices.empty();
}

bool load_model_mesh(const std::string& path, MeshData& out) {
    std::string ext;
    size_t dot = path.find_last_of('.');
    if (dot != std::string::npos) {
        ext = path.substr(dot);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
    }
    if (ext == ".obj") return load_obj_mesh(path, out);
    if (ext == ".glb" || ext == ".gltf") return load_gltf_mesh(path, out);
    if (ext == ".fbx") return load_fbx_mesh(path, out);
    std::cerr << "[vcli] Unsupported 3D model format: '" << ext << "' (supported: .obj, .glb, .gltf, .fbx)\n";
    return false;
}

} // namespace lv
