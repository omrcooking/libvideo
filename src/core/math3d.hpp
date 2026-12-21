#pragma once

#include <cmath>
#include <cstring>

namespace lv::m3d {

constexpr float kPi = 3.14159265358979323846f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

inline float dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline Vec3 normalize(const Vec3& v) {
    float len = std::sqrt(dot(v, v));
    if (len < 1e-6f) return {0.0f, 0.0f, 1.0f};
    return {v.x / len, v.y / len, v.z / len};
}

inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) {
    return {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t
    };
}

// Column-major 4x4 matrix
struct Mat4 {
    float m[16] = {};

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    static Mat4 multiply(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.m[col * 4 + row] =
                    a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                    a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                    a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                    a.m[3 * 4 + row] * b.m[col * 4 + 3];
            }
        }
        return r;
    }

    static Mat4 translate(const Vec3& t) {
        Mat4 r = identity();
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static Mat4 scale(const Vec3& s) {
        Mat4 r = identity();
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        return r;
    }

    static Mat4 rotate_x(float deg) {
        float rad = deg * kPi / 180.0f;
        float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity();
        r.m[5] = c;  r.m[9]  = -s;
        r.m[6] = s;  r.m[10] = c;
        return r;
    }

    static Mat4 rotate_y(float deg) {
        float rad = deg * kPi / 180.0f;
        float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity();
        r.m[0] = c;   r.m[8]  = s;
        r.m[2] = -s;  r.m[10] = c;
        return r;
    }

    static Mat4 rotate_z(float deg) {
        float rad = deg * kPi / 180.0f;
        float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity();
        r.m[0] = c;  r.m[4] = -s;
        r.m[1] = s;  r.m[5] = c;
        return r;
    }

    static Mat4 trs(const Vec3& pos, const Vec3& rot_deg, const Vec3& scl) {
        Mat4 T = translate(pos);
        Mat4 Ry = rotate_y(rot_deg.y);
        Mat4 Rx = rotate_x(rot_deg.x);
        Mat4 Rz = rotate_z(rot_deg.z);
        Mat4 S = scale(scl);
        return multiply(T, multiply(Ry, multiply(Rx, multiply(Rz, S))));
    }

    static Mat4 perspective(float fov_deg, float aspect, float z_near, float z_far, bool flip_y) {
        float f = 1.0f / std::tan((fov_deg * kPi / 180.0f) * 0.5f);
        Mat4 r;
        r.m[0]  = f / (aspect > 1e-6f ? aspect : 1.0f);
        r.m[5]  = flip_y ? -f : f;
        r.m[10] = -(z_far + z_near) / (z_far - z_near);
        r.m[11] = -1.0f;
        r.m[14] = -(2.0f * z_far * z_near) / (z_far - z_near);
        return r;
    }

    static Mat4 look_at(const Vec3& eye, const Vec3& target, const Vec3& up) {
        Vec3 f = normalize(target - eye);
        Vec3 s = normalize(cross(f, up));
        Vec3 u = cross(s, f);
        Mat4 r = identity();
        r.m[0]  = s.x;  r.m[4]  = s.y;  r.m[8]  = s.z;
        r.m[1]  = u.x;  r.m[5]  = u.y;  r.m[9]  = u.z;
        r.m[2]  = -f.x; r.m[6]  = -f.y; r.m[10] = -f.z;
        r.m[12] = -dot(s, eye);
        r.m[13] = -dot(u, eye);
        r.m[14] = dot(f, eye);
        return r;
    }
};

} // namespace lv::m3d
