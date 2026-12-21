#pragma once

#include "gl_loader.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lv {

struct Vertex3D {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};

struct MeshData {
    std::vector<Vertex3D> vertices;
    std::vector<uint32_t> indices;
};

struct GpuMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei index_count = 0;

    void destroy();
};

MeshData make_box_mesh(float w = 1.0f, float h = 1.0f, float d = 1.0f);
MeshData make_sphere_mesh(float radius = 0.5f, int segments = 32, int rings = 20);
MeshData make_cylinder_mesh(float radius = 0.5f, float height = 1.0f, int segments = 32);
MeshData make_cone_mesh(float radius = 0.5f, float height = 1.0f, int segments = 32);
MeshData make_torus_mesh(float major_r = 0.6f, float minor_r = 0.22f, int major_seg = 40, int minor_seg = 20);
MeshData make_plane_mesh(float w = 10.0f, float d = 10.0f);
bool load_obj_mesh(const std::string& path, MeshData& out);
bool load_gltf_mesh(const std::string& path, MeshData& out);
bool load_fbx_mesh(const std::string& path, MeshData& out);
bool load_model_mesh(const std::string& path, MeshData& out);

GpuMesh upload_mesh(const MeshData& data);

} // namespace lv
