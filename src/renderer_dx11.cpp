#if defined(_WIN32)

#include "renderer_dx.hpp"

#include "encoder.hpp"
#include "font_atlas.hpp"
#include "hlsl_shaders.hpp"
#include "math3d.hpp"
#include "mesh3d.hpp"
#include "scene.hpp"

#ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

#include "../third_party/stb_image.h"
#include "../third_party/stb_truetype.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace lv {

namespace {

constexpr float kPi = 3.14159265358979323846f;

int dx_make_even(int v) {
    v = std::max(16, v);
    return (v % 2 == 0) ? v : (v + 1);
}

void dx_anchor_center(Anchor anchor, float x, float y, float w, float h, float& cx, float& cy) {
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

void dx_build_ortho(float* m, int w, int h) {
    // Top-left (0,0) -> NDC (-1,+1), bottom-right (w,h) -> NDC (+1,-1)
    std::memset(m, 0, 16 * sizeof(float));
    m[0]  =  2.0f / static_cast<float>(w);
    m[5]  = -2.0f / static_cast<float>(h);
    m[10] =  1.0f;
    m[12] = -1.0f;
    m[13] =  1.0f;
    m[15] =  1.0f;
}

m3d::Mat4 dx_perspective(float fov_deg, float aspect, float z_near, float z_far) {
    // Direct3D depth range [0, 1]
    float f = 1.0f / std::tan((fov_deg * kPi / 180.0f) * 0.5f);
    m3d::Mat4 r;
    r.m[0]  = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5]  = f;
    r.m[10] = z_far / (z_near - z_far);
    r.m[11] = -1.0f;
    r.m[14] = (z_near * z_far) / (z_near - z_far);
    return r;
}

std::string wide_to_utf8(const wchar_t* ws) {
    if (!ws || !*ws) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), len, nullptr, nullptr);
    return out;
}

bool compile_hlsl(const char* src, const char* entry, const char* profile, ComPtr<ID3DBlob>& out_blob, const char* label) {
    ComPtr<ID3DBlob> err;
    HRESULT hr = D3DCompile(src, std::strlen(src), label, nullptr, nullptr, entry, profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out_blob, &err);
    if (FAILED(hr)) {
        std::cerr << "[vcli dx11] HLSL compile failed (" << label << "): "
                  << (err ? static_cast<const char*>(err->GetBufferPointer()) : "unknown") << "\n";
        return false;
    }
    return true;
}

// CPU-side font atlas for DX11/DX12 (no OpenGL dependency!)
struct CpuGlyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float w = 0, h = 0, ox = 0, oy = 0, adv = 0;
};

struct CpuFontAtlas {
    bool valid = false;
    float bake_size = 64.0f;
    float scale = 1.0f;
    float ascent = 0.0f;
    std::vector<unsigned char> ttf;
    stbtt_fontinfo info = {};
    int aw = 1024, ah = 1024;
    int px = 2, py = 2, rh = 0;
    std::vector<unsigned char> pixels;
    bool dirty = false;
    std::unordered_map<uint32_t, CpuGlyph> glyphs;

    bool load(const std::string& path, float size = 64.0f) {
        std::string p = path.empty() ? FontAtlas::find_system_font() : path;
        if (p.empty() || !fs::exists(p)) return false;
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs) return false;
        ifs.seekg(0, std::ios::end);
        auto sz = ifs.tellg();
        if (sz <= 0) return false;
        ifs.seekg(0, std::ios::beg);
        ttf.resize(static_cast<size_t>(sz));
        ifs.read(reinterpret_cast<char*>(ttf.data()), sz);
        int off = stbtt_GetFontOffsetForIndex(ttf.data(), 0);
        if (off < 0 || !stbtt_InitFont(&info, ttf.data(), off)) return false;
        bake_size = size;
        scale = stbtt_ScaleForPixelHeight(&info, bake_size);
        int a = 0, d = 0, lg = 0;
        stbtt_GetFontVMetrics(&info, &a, &d, &lg);
        ascent = a * scale;
        pixels.assign(static_cast<size_t>(aw * ah), 0);
        valid = true;
        for (uint32_t cp = 32; cp <= 126; ++cp) ensure(cp);
        const uint32_t tr[] = {0x00C7,0x00E7,0x011E,0x011F,0x0130,0x0131,0x00D6,0x00F6,0x015E,0x015F,0x00DC,0x00FC,0x2022,0x2013,0x2014,0x2026};
        for (uint32_t cp : tr) ensure(cp);
        return true;
    }

    const CpuGlyph& ensure(uint32_t cp) {
        auto it = glyphs.find(cp);
        if (it != glyphs.end()) return it->second;
        int gi = stbtt_FindGlyphIndex(&info, static_cast<int>(cp));
        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&info, gi, &adv, &lsb);
        int x0=0,y0=0,x1=0,y1=0;
        stbtt_GetGlyphBitmapBox(&info, gi, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        CpuGlyph g;
        g.adv = adv * scale; g.ox = (float)x0; g.oy = (float)y0; g.w = (float)gw; g.h = (float)gh;
        if (gw > 0 && gh > 0) {
            if (px + gw + 2 >= aw) { px = 2; py += rh + 2; rh = 0; }
            if (py + gh + 2 < ah) {
                stbtt_MakeGlyphBitmap(&info, pixels.data() + py * aw + px, gw, gh, aw, scale, scale, gi);
                g.u0 = (float)px / aw; g.v0 = (float)py / ah;
                g.u1 = (float)(px + gw) / aw; g.v1 = (float)(py + gh) / ah;
                px += gw + 2; rh = std::max(rh, gh); dirty = true;
            }
        }
        return glyphs.emplace(cp, g).first->second;
    }

    float measure_line(const std::string& line, float fsize) {
        float s = fsize / bake_size, w = 0;
        size_t i = 0;
        while (i < line.size()) w += ensure(FontAtlas::next_utf8(line, i)).adv * s;
        return w;
    }

    std::vector<std::string> wrap_text(const std::string& text, float fsize, float max_w) {
        std::vector<std::string> lines;
        std::istringstream iss(text);
        std::string raw;
        while (std::getline(iss, raw)) {
            if (!raw.empty() && raw.back() == '\r') raw.pop_back();
            if (max_w <= 0 || measure_line(raw, fsize) <= max_w) { lines.push_back(raw); continue; }
            std::istringstream ws(raw);
            std::string word, cur;
            while (ws >> word) {
                std::string cand = cur.empty() ? word : (cur + " " + word);
                if (!cur.empty() && measure_line(cand, fsize) > max_w) { lines.push_back(cur); cur = word; }
                else cur = cand;
            }
            if (!cur.empty()) lines.push_back(cur);
        }
        if (lines.empty()) lines.push_back("");
        return lines;
    }
};

struct D3D11Mesh {
    ComPtr<ID3D11Buffer> vb;
    ComPtr<ID3D11Buffer> ib;
    UINT index_count = 0;
};

struct D3D11Tex {
    ComPtr<ID3D11ShaderResourceView> srv;
    int w = 0, h = 0;
};

struct D3D11Font {
    CpuFontAtlas cpu;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
};

} // namespace

BuildStats run_render_dx11(const Project& project, const BuildConfig& cfg) {
    BuildStats stats;
    stats.backend_requested = backend_to_string(cfg.backend);
    stats.backend_active = "dx11";
    stats.backend_fallback = false;

    if (!FFmpegEncoder::is_ffmpeg_available()) {
        stats.error_message = "ffmpeg not found in PATH.";
        return stats;
    }

    int base_w = (cfg.width_override > 0) ? cfg.width_override : project.width;
    int base_h = (cfg.height_override > 0) ? cfg.height_override : project.height;
    int out_w = dx_make_even(static_cast<int>(std::round(base_w * cfg.scale)));
    int out_h = dx_make_even(static_cast<int>(std::round(base_h * cfg.scale)));
    int fps = std::max(1, (cfg.fps_override > 0) ? cfg.fps_override : project.fps);
    int total_frames = std::max(1, static_cast<int>(std::round(project.duration * fps)));

    stats.width = out_w; stats.height = out_h; stats.fps = fps; stats.frames = total_frames;
    stats.output_path = cfg.output_path;

    // Create Direct3D 11 hardware device
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 2, D3D11_SDK_VERSION, &device, &chosen, &ctx);
    if (FAILED(hr)) {
        stats.error_message = "D3D11CreateDevice failed (no compatible DX11 GPU found).";
        return stats;
    }

    // Query GPU adapter name
    ComPtr<IDXGIDevice> dxgi_dev;
    if (SUCCEEDED(device.As(&dxgi_dev))) {
        ComPtr<IDXGIAdapter> adapter;
        if (SUCCEEDED(dxgi_dev->GetAdapter(&adapter))) {
            DXGI_ADAPTER_DESC desc = {};
            if (SUCCEEDED(adapter->GetDesc(&desc))) {
                stats.gl_renderer = wide_to_utf8(desc.Description) + " (Direct3D 11)";
            }
        }
    }

    // Offscreen Render Target + Staging Readback + Depth Buffer
    D3D11_TEXTURE2D_DESC rt_desc = {};
    rt_desc.Width = out_w; rt_desc.Height = out_h;
    rt_desc.MipLevels = 1; rt_desc.ArraySize = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Usage = D3D11_USAGE_DEFAULT;
    rt_desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt_tex;
    ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(device->CreateTexture2D(&rt_desc, nullptr, &rt_tex)) ||
        FAILED(device->CreateRenderTargetView(rt_tex.Get(), nullptr, &rtv))) {
        stats.error_message = "Failed to create DX11 render target.";
        return stats;
    }

    D3D11_TEXTURE2D_DESC st_desc = rt_desc;
    st_desc.Usage = D3D11_USAGE_STAGING;
    st_desc.BindFlags = 0;
    st_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&st_desc, nullptr, &staging))) {
        stats.error_message = "Failed to create DX11 staging readback buffer.";
        return stats;
    }

    D3D11_TEXTURE2D_DESC ds_desc = {};
    ds_desc.Width = out_w; ds_desc.Height = out_h;
    ds_desc.MipLevels = 1; ds_desc.ArraySize = 1;
    ds_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ds_desc.SampleDesc.Count = 1;
    ds_desc.Usage = D3D11_USAGE_DEFAULT;
    ds_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> ds_tex;
    ComPtr<ID3D11DepthStencilView> dsv;
    device->CreateTexture2D(&ds_desc, nullptr, &ds_tex);
    device->CreateDepthStencilView(ds_tex.Get(), nullptr, &dsv);

    // Compile HLSL shaders
    ComPtr<ID3DBlob> qvs_b, sps_b, ips_b, tvs_b, tps_b, mvs_b, mps_b;
    if (!compile_hlsl(hlsl::kQuadVS, "main", "vs_5_0", qvs_b, "quad_vs") ||
        !compile_hlsl(hlsl::kShapePS, "main", "ps_5_0", sps_b, "shape_ps") ||
        !compile_hlsl(hlsl::kImagePS, "main", "ps_5_0", ips_b, "image_ps") ||
        !compile_hlsl(hlsl::kTextVS, "main", "vs_5_0", tvs_b, "text_vs") ||
        !compile_hlsl(hlsl::kTextPS, "main", "ps_5_0", tps_b, "text_ps") ||
        !compile_hlsl(hlsl::kMesh3DVS, "main", "vs_5_0", mvs_b, "mesh_vs") ||
        !compile_hlsl(hlsl::kMesh3DPS, "main", "ps_5_0", mps_b, "mesh_ps")) {
        stats.error_message = "HLSL shader compilation failed on DX11.";
        return stats;
    }

    ComPtr<ID3D11VertexShader> quad_vs, text_vs, mesh_vs;
    ComPtr<ID3D11PixelShader> shape_ps, image_ps, text_ps, mesh_ps;
    device->CreateVertexShader(qvs_b->GetBufferPointer(), qvs_b->GetBufferSize(), nullptr, &quad_vs);
    device->CreatePixelShader(sps_b->GetBufferPointer(), sps_b->GetBufferSize(), nullptr, &shape_ps);
    device->CreatePixelShader(ips_b->GetBufferPointer(), ips_b->GetBufferSize(), nullptr, &image_ps);
    device->CreateVertexShader(tvs_b->GetBufferPointer(), tvs_b->GetBufferSize(), nullptr, &text_vs);
    device->CreatePixelShader(tps_b->GetBufferPointer(), tps_b->GetBufferSize(), nullptr, &text_ps);
    device->CreateVertexShader(mvs_b->GetBufferPointer(), mvs_b->GetBufferSize(), nullptr, &mesh_vs);
    device->CreatePixelShader(mps_b->GetBufferPointer(), mps_b->GetBufferSize(), nullptr, &mesh_ps);

    D3D11_INPUT_ELEMENT_DESC q_layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ComPtr<ID3D11InputLayout> quad_il, mesh_il;
    device->CreateInputLayout(q_layout, 2, qvs_b->GetBufferPointer(), qvs_b->GetBufferSize(), &quad_il);

    D3D11_INPUT_ELEMENT_DESC m_layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(m_layout, 3, mvs_b->GetBufferPointer(), mvs_b->GetBufferSize(), &mesh_il);

    // States
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D11BlendState> blend_state;
    device->CreateBlendState(&bd, &blend_state);

    D3D11_DEPTH_STENCIL_DESC dsd_on = {}, dsd_off = {};
    dsd_on.DepthEnable = TRUE; dsd_on.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dsd_on.DepthFunc = D3D11_COMPARISON_LESS;
    dsd_off.DepthEnable = FALSE; dsd_off.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ComPtr<ID3D11DepthStencilState> ds_on, ds_off;
    device->CreateDepthStencilState(&dsd_on, &ds_on);
    device->CreateDepthStencilState(&dsd_off, &ds_off);

    D3D11_RASTERIZER_DESC rd_solid = {}, rd_wire = {};
    rd_solid.FillMode = D3D11_FILL_SOLID; rd_solid.CullMode = D3D11_CULL_NONE; rd_solid.DepthClipEnable = TRUE;
    rd_wire.FillMode = D3D11_FILL_WIREFRAME; rd_wire.CullMode = D3D11_CULL_NONE; rd_wire.DepthClipEnable = TRUE;
    ComPtr<ID3D11RasterizerState> rs_solid, rs_wire;
    device->CreateRasterizerState(&rd_solid, &rs_solid);
    device->CreateRasterizerState(&rd_wire, &rs_wire);

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ComPtr<ID3D11SamplerState> sampler;
    device->CreateSamplerState(&sd, &sampler);

    // Static quad VB
    const float qv[] = {
        -0.5f,-0.5f,0,0,  0.5f,-0.5f,1,0,  0.5f,0.5f,1,1,
        -0.5f,-0.5f,0,0,  0.5f, 0.5f,1,1, -0.5f,0.5f,0,1
    };
    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = sizeof(qv); vbd.Usage = D3D11_USAGE_IMMUTABLE; vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init_d = {qv, 0, 0};
    ComPtr<ID3D11Buffer> quad_vb;
    device->CreateBuffer(&vbd, &init_d, &quad_vb);

    auto make_cb = [&](UINT bytes) -> ComPtr<ID3D11Buffer> {
        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = (bytes + 15) & ~15u;
        cbd.Usage = D3D11_USAGE_DEFAULT;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> b;
        device->CreateBuffer(&cbd, nullptr, &b);
        return b;
    };
    auto quad_cb = make_cb(sizeof(hlsl::QuadCB));
    auto text_cb = make_cb(sizeof(hlsl::TextCB));
    auto mesh_cb = make_cb(sizeof(hlsl::MeshCB));

    // Scale project 2D coords if output resolution differs from .lv
    Project rp = project;
    if (out_w != project.width || out_h != project.height) {
        float sx = (float)out_w / project.width, sy = (float)out_h / project.height, s = std::min(sx, sy);
        rp.width = out_w; rp.height = out_h;
        for (auto& e : rp.elements) {
            if (is_3d_type(e.type)) continue;
            e.x *= sx; e.y *= sy; e.x2 *= sx; e.y2 *= sy; e.w *= sx; e.h *= sy;
            e.r *= s; e.radius *= s; e.stroke_width *= s; e.font_size *= s; e.max_width *= sx;
            for (auto& kf : e.keyframes) {
                if (kf.x) *kf.x *= sx; if (kf.y) *kf.y *= sy; if (kf.x2) *kf.x2 *= sx; if (kf.y2) *kf.y2 *= sy;
                if (kf.w) *kf.w *= sx; if (kf.h) *kf.h *= sy; if (kf.r) *kf.r *= s; if (kf.radius) *kf.radius *= s;
                if (kf.stroke_width) *kf.stroke_width *= s; if (kf.font_size) *kf.font_size *= s;
            }
        }
    }

    // Asset caches
    std::unordered_map<std::string, D3D11Mesh> mesh_cache;
    std::unordered_map<std::string, D3D11Tex> img_cache;
    std::unordered_map<std::string, D3D11Font> font_cache;
    std::string sys_font = FontAtlas::find_system_font();

    auto get_mesh = [&](const Element& elem) -> D3D11Mesh* {
        std::string key;
        if (elem.type == ElementType::Mesh) key = "obj:" + resolve_asset_path(rp.base_dir, elem.src);
        else if (elem.type == ElementType::Box) key = "box:" + std::to_string(elem.w) + "," + std::to_string(elem.h) + "," + std::to_string(elem.d);
        else if (elem.type == ElementType::Sphere) key = "sph:" + std::to_string(elem.r) + "," + std::to_string(elem.segments);
        else if (elem.type == ElementType::Cylinder) key = "cyl:" + std::to_string(elem.r) + "," + std::to_string(elem.h) + "," + std::to_string(elem.segments);
        else if (elem.type == ElementType::Cone) key = "cone:" + std::to_string(elem.r) + "," + std::to_string(elem.h) + "," + std::to_string(elem.segments);
        else if (elem.type == ElementType::Torus) key = "tor:" + std::to_string(elem.r) + "," + std::to_string(elem.tube) + "," + std::to_string(elem.segments);
        else if (elem.type == ElementType::Plane) key = "pln:" + std::to_string(elem.w) + "," + std::to_string(elem.d);
        auto it = mesh_cache.find(key);
        if (it != mesh_cache.end()) return &it->second;
        MeshData md;
        switch (elem.type) {
            case ElementType::Box: md = make_box_mesh(elem.w, elem.h, elem.d); break;
            case ElementType::Sphere: md = make_sphere_mesh(elem.r, elem.segments, std::max(10, elem.segments * 2 / 3)); break;
            case ElementType::Cylinder: md = make_cylinder_mesh(elem.r, elem.h, elem.segments); break;
            case ElementType::Cone: md = make_cone_mesh(elem.r, elem.h, elem.segments); break;
            case ElementType::Torus: md = make_torus_mesh(elem.r, elem.tube, elem.segments, std::max(10, elem.segments / 2)); break;
            case ElementType::Plane: md = make_plane_mesh(elem.w, elem.d); break;
            case ElementType::Mesh: load_model_mesh(resolve_asset_path(rp.base_dir, elem.src), md); break;
            default: break;
        }
        D3D11Mesh dm;
        if (!md.vertices.empty() && !md.indices.empty()) {
            D3D11_BUFFER_DESC b1 = {}; b1.ByteWidth = (UINT)(md.vertices.size() * sizeof(Vertex3D)); b1.Usage = D3D11_USAGE_IMMUTABLE; b1.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA s1 = {md.vertices.data(), 0, 0};
            device->CreateBuffer(&b1, &s1, &dm.vb);
            D3D11_BUFFER_DESC b2 = {}; b2.ByteWidth = (UINT)(md.indices.size() * sizeof(uint32_t)); b2.Usage = D3D11_USAGE_IMMUTABLE; b2.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA s2 = {md.indices.data(), 0, 0};
            device->CreateBuffer(&b2, &s2, &dm.ib);
            dm.index_count = (UINT)md.indices.size();
        }
        return &mesh_cache.emplace(key, std::move(dm)).first->second;
    };

    auto get_img = [&](const std::string& path) -> D3D11Tex* {
        auto it = img_cache.find(path);
        if (it != img_cache.end()) return &it->second;
        int w=0,h=0,ch=0;
        stbi_set_flip_vertically_on_load(0);
        unsigned char* px = stbi_load(path.c_str(), &w, &h, &ch, 4);
        D3D11Tex dt;
        if (px) {
            D3D11_TEXTURE2D_DESC td = {}; td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA sd2 = {px, (UINT)(w * 4), 0};
            ComPtr<ID3D11Texture2D> t;
            if (SUCCEEDED(device->CreateTexture2D(&td, &sd2, &t))) device->CreateShaderResourceView(t.Get(), nullptr, &dt.srv);
            dt.w = w; dt.h = h;
            stbi_image_free(px);
        }
        return &img_cache.emplace(path, std::move(dt)).first->second;
    };

    auto get_font = [&](const std::string& path) -> D3D11Font* {
        std::string key = path.empty() ? sys_font : path;
        auto it = font_cache.find(key);
        if (it != font_cache.end()) return &it->second;
        D3D11Font df;
        if (df.cpu.load(key, 64.0f)) {
            D3D11_TEXTURE2D_DESC td = {}; td.Width = df.cpu.aw; td.Height = df.cpu.ah; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA sd2 = {df.cpu.pixels.data(), (UINT)df.cpu.aw, 0};
            device->CreateTexture2D(&td, &sd2, &df.tex);
            device->CreateShaderResourceView(df.tex.Get(), nullptr, &df.srv);
            df.cpu.dirty = false;
        }
        return &font_cache.emplace(key, std::move(df)).first->second;
    };

    // Dynamic text VB
    ComPtr<ID3D11Buffer> text_vb;
    UINT text_vb_cap = 0;

    float ortho[16];
    dx_build_ortho(ortho, out_w, out_h);

    auto draw_quad = [&](float cx, float cy, float w, float h, float rot_deg, float radius, int kind,
                         const Color& c1, const Color& c2, float grad_deg, float sw, const Color& sc,
                         float opacity, ID3D11ShaderResourceView* img_srv, const float uv[4]) {
        hlsl::QuadCB cb = {};
        std::memcpy(cb.proj, ortho, sizeof(ortho));
        cb.center[0] = cx; cb.center[1] = cy;
        cb.size[0] = w + 2.0f; cb.size[1] = h + 2.0f;
        cb.rotation = rot_deg * kPi / 180.0f;
        cb.radius = radius; cb.shape_kind = kind;
        cb.grad_angle = grad_deg * kPi / 180.0f;
        cb.color1[0]=c1.r; cb.color1[1]=c1.g; cb.color1[2]=c1.b; cb.color1[3]=c1.a;
        cb.color2[0]=c2.r; cb.color2[1]=c2.g; cb.color2[2]=c2.b; cb.color2[3]=c2.a;
        cb.stroke_color[0]=sc.r; cb.stroke_color[1]=sc.g; cb.stroke_color[2]=sc.b; cb.stroke_color[3]=sc.a;
        cb.stroke_width = sw; cb.opacity = opacity;
        if (uv) std::memcpy(cb.uv_rect, uv, 4 * sizeof(float));
        else { cb.uv_rect[0]=0; cb.uv_rect[1]=0; cb.uv_rect[2]=1; cb.uv_rect[3]=1; }

        ctx->UpdateSubresource(quad_cb.Get(), 0, nullptr, &cb, 0, 0);
        UINT stride = 16, off = 0;
        ctx->IASetInputLayout(quad_il.Get());
        ctx->IASetVertexBuffers(0, 1, quad_vb.GetAddressOf(), &stride, &off);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(quad_vs.Get(), nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, quad_cb.GetAddressOf());
        ctx->PSSetShader(img_srv ? image_ps.Get() : shape_ps.Get(), nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, quad_cb.GetAddressOf());
        if (img_srv) {
            ctx->PSSetShaderResources(0, 1, &img_srv);
            ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
        }
        ctx->Draw(6, 0);
    };

    // Open FFmpeg pipe
    EncodeOptions eopts;
    eopts.output_path = cfg.output_path; eopts.format = cfg.format;
    eopts.width = out_w; eopts.height = out_h; eopts.fps = fps;
    eopts.duration = rp.duration; eopts.hwaccel = cfg.hwaccel;
    eopts.preset = cfg.preset; eopts.crf = cfg.crf; eopts.quiet = cfg.json_output;
    FFmpegEncoder encoder;
    if (!encoder.open(eopts, rp)) {
        stats.error_message = "Failed to open FFmpeg encoding pipe.";
        return stats;
    }
    stats.codec = encoder.chosen_codec();

    std::vector<unsigned char> frame_buf(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4);
    D3D11_VIEWPORT vp = {0, 0, (float)out_w, (float)out_h, 0.0f, 1.0f};
    auto t0 = std::chrono::steady_clock::now();
    bool write_ok = true;

    for (int frame = 0; frame < total_frames; ++frame) {
        double time_sec = static_cast<double>(frame) / static_cast<double>(fps);

        ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        ctx->RSSetViewports(1, &vp);
        float clear_col[4] = {rp.background.r, rp.background.g, rp.background.b, rp.background.a};
        ctx->ClearRenderTargetView(rtv.Get(), clear_col);
        ctx->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        ctx->OMSetBlendState(blend_state.Get(), nullptr, 0xFFFFFFFF);
        ctx->OMSetDepthStencilState(ds_off.Get(), 0);
        ctx->RSSetState(rs_solid.Get());

        // Optional background gradient
        if (rp.background2.has_value()) {
            draw_quad(out_w * 0.5f, out_h * 0.5f, (float)out_w, (float)out_h, 0.0f, 0.0f, 0,
                      rp.background, *rp.background2, rp.background_angle, 0.0f, rp.background, 1.0f, nullptr, nullptr);
        }

        // Pass 1: 3D
        EvaluatedCamera cam = evaluate_camera(rp.camera, time_sec);
        float aspect = (float)out_w / std::max(1.0f, (float)out_h);
        m3d::Mat4 proj3d = dx_perspective(cam.fov, aspect, cam.near_plane, cam.far_plane);
        m3d::Mat4 view3d = m3d::Mat4::look_at(cam.pos, cam.target, cam.up);
        m3d::Mat4 vp3d = m3d::Mat4::multiply(proj3d, view3d);

        ctx->OMSetDepthStencilState(ds_on.Get(), 0);
        for (const auto& elem : rp.elements) {
            if (!is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;
            D3D11Mesh* dm = get_mesh(elem);
            if (!dm || dm->index_count == 0) continue;

            m3d::Mat4 model = m3d::Mat4::trs(ev.pos, ev.rot, ev.scale3);
            hlsl::MeshCB cb = {};
            std::memcpy(cb.model, model.m, sizeof(model.m));
            std::memcpy(cb.view_proj, vp3d.m, sizeof(vp3d.m));
            cb.cam_pos_ambient[0]=cam.pos.x; cb.cam_pos_ambient[1]=cam.pos.y; cb.cam_pos_ambient[2]=cam.pos.z; cb.cam_pos_ambient[3]=rp.ambient;
            cb.albedo[0]=ev.color.r; cb.albedo[1]=ev.color.g; cb.albedo[2]=ev.color.b; cb.albedo[3]=ev.color.a;
            int lc = std::min(4, (int)rp.lights.size());
            cb.mat_params[0]=ev.metallic; cb.mat_params[1]=ev.roughness; cb.mat_params[2]=ev.opacity; cb.mat_params[3]=(float)lc;
            Color em = elem.emissive.value_or(Color{0,0,0,1});
            float es = elem.emissive.has_value() ? ev.emissive_strength : 0.0f;
            cb.emissive[0]=em.r*es; cb.emissive[1]=em.g*es; cb.emissive[2]=em.b*es;
            for (int li = 0; li < lc; ++li) {
                const auto& l = rp.lights[li];
                cb.light_pos[li][0]=l.pos.x; cb.light_pos[li][1]=l.pos.y; cb.light_pos[li][2]=l.pos.z; cb.light_pos[li][3]=l.is_point ? 1.0f : 0.0f;
                cb.light_color[li][0]=l.color.r*l.intensity; cb.light_color[li][1]=l.color.g*l.intensity; cb.light_color[li][2]=l.color.b*l.intensity;
            }
            ctx->UpdateSubresource(mesh_cb.Get(), 0, nullptr, &cb, 0, 0);
            ctx->RSSetState(elem.wireframe ? rs_wire.Get() : rs_solid.Get());
            UINT stride = sizeof(Vertex3D), off = 0;
            ctx->IASetInputLayout(mesh_il.Get());
            ctx->IASetVertexBuffers(0, 1, dm->vb.GetAddressOf(), &stride, &off);
            ctx->IASetIndexBuffer(dm->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(mesh_vs.Get(), nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, mesh_cb.GetAddressOf());
            ctx->PSSetShader(mesh_ps.Get(), nullptr, 0);
            ctx->PSSetConstantBuffers(0, 1, mesh_cb.GetAddressOf());
            ctx->DrawIndexed(dm->index_count, 0, 0);
        }

        // Pass 2: 2D overlays
        ctx->OMSetDepthStencilState(ds_off.Get(), 0);
        ctx->RSSetState(rs_solid.Get());
        for (const auto& elem : rp.elements) {
            if (is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;

            if (elem.type == ElementType::Rect || elem.type == ElementType::RoundedRect) {
                float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                dx_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                          ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                          ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity, nullptr, nullptr);
            } else if (elem.type == ElementType::Circle) {
                float d = ev.r * 2.0f * ev.scale, cx=0, cy=0;
                dx_anchor_center(elem.anchor, ev.x, ev.y, d, d, cx, cy);
                draw_quad(cx, cy, d, d, ev.rotation, 0.0f, 1,
                          ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                          ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity, nullptr, nullptr);
            } else if (elem.type == ElementType::Line) {
                float dx = ev.x2 - ev.x, dy = ev.y2 - ev.y, len = std::sqrt(dx*dx+dy*dy);
                if (len >= 0.1f) {
                    float t = std::max(1.0f, ev.stroke_width > 0 ? ev.stroke_width : 4.0f) * ev.scale;
                    draw_quad((ev.x+ev.x2)*0.5f, (ev.y+ev.y2)*0.5f, len, t, std::atan2(dy,dx)*180.0f/kPi, t*0.5f, 0,
                              ev.color, ev.color, 0.0f, 0.0f, ev.color, ev.opacity, nullptr, nullptr);
                }
            } else if (elem.type == ElementType::Image && !elem.src.empty()) {
                D3D11Tex* dt = get_img(resolve_asset_path(rp.base_dir, elem.src));
                if (!dt || !dt->srv) continue;
                float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                dx_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                float uv[4] = {0,0,1,1};
                draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                          ev.color, ev.color, 0.0f, 0.0f, ev.color, ev.opacity, dt->srv.Get(), uv);
            } else if (elem.type == ElementType::Text && !elem.text.empty()) {
                std::string fpath = elem.font.empty() ? (rp.default_font.empty() ? "" : resolve_asset_path(rp.base_dir, rp.default_font))
                                                      : resolve_asset_path(rp.base_dir, elem.font);
                D3D11Font* df = get_font(fpath);
                if (!df || !df->cpu.valid) continue;
                float fsize = ev.font_size * ev.scale;
                float s = fsize / df->cpu.bake_size;
                float lstep = fsize * elem.line_height;
                auto lines = df->cpu.wrap_text(elem.text, fsize, elem.max_width > 0 ? elem.max_width * ev.scale : 0.0f);
                float max_lw = 0; std::vector<float> lws;
                for (auto& ln : lines) { float lw = df->cpu.measure_line(ln, fsize); lws.push_back(lw); max_lw = std::max(max_lw, lw); }
                float total_h = lines.size() * lstep;
                float sx = ev.x, sy = ev.y;
                if (elem.anchor == Anchor::TopCenter || elem.anchor == Anchor::Center || elem.anchor == Anchor::BottomCenter) sx -= max_lw * 0.5f;
                else if (elem.anchor == Anchor::TopRight || elem.anchor == Anchor::CenterRight || elem.anchor == Anchor::BottomRight) sx -= max_lw;
                if (elem.anchor == Anchor::CenterLeft || elem.anchor == Anchor::Center || elem.anchor == Anchor::CenterRight) sy -= total_h * 0.5f;
                else if (elem.anchor == Anchor::BottomLeft || elem.anchor == Anchor::BottomCenter || elem.anchor == Anchor::BottomRight) sy -= total_h;
                std::vector<float> verts;
                float by = sy + df->cpu.ascent * s;
                for (size_t li = 0; li < lines.size(); ++li) {
                    float px = sx;
                    if (elem.align == Align::Center) px += (max_lw - lws[li]) * 0.5f;
                    else if (elem.align == Align::Right) px += (max_lw - lws[li]);
                    size_t i = 0;
                    while (i < lines[li].size()) {
                        const auto& g = df->cpu.ensure(FontAtlas::next_utf8(lines[li], i));
                        if (g.w > 0 && g.h > 0) {
                            float x0 = px + g.ox * s, y0 = by + g.oy * s, x1 = x0 + g.w * s, y1 = y0 + g.h * s;
                            float q[] = {x0,y0,g.u0,g.v0, x1,y0,g.u1,g.v0, x1,y1,g.u1,g.v1, x0,y0,g.u0,g.v0, x1,y1,g.u1,g.v1, x0,y1,g.u0,g.v1};
                            verts.insert(verts.end(), std::begin(q), std::end(q));
                        }
                        px += g.adv * s;
                    }
                    by += lstep;
                }
                if (df->cpu.dirty) {
                    ctx->UpdateSubresource(df->tex.Get(), 0, nullptr, df->cpu.pixels.data(), (UINT)df->cpu.aw, 0);
                    df->cpu.dirty = false;
                }
                if (verts.empty()) continue;
                UINT needed = (UINT)(verts.size() * sizeof(float));
                if (needed > text_vb_cap) {
                    text_vb_cap = needed * 2;
                    D3D11_BUFFER_DESC b = {}; b.ByteWidth = text_vb_cap; b.Usage = D3D11_USAGE_DYNAMIC;
                    b.BindFlags = D3D11_BIND_VERTEX_BUFFER; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                    device->CreateBuffer(&b, nullptr, &text_vb);
                }
                D3D11_MAPPED_SUBRESOURCE ms = {};
                if (SUCCEEDED(ctx->Map(text_vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
                    std::memcpy(ms.pData, verts.data(), needed);
                    ctx->Unmap(text_vb.Get(), 0);
                }
                hlsl::TextCB cb = {};
                std::memcpy(cb.proj, ortho, sizeof(ortho));
                cb.pivot[0] = sx + max_lw * 0.5f; cb.pivot[1] = sy + total_h * 0.5f;
                cb.rotation = ev.rotation * kPi / 180.0f; cb.opacity = ev.opacity;
                cb.color[0]=ev.color.r; cb.color[1]=ev.color.g; cb.color[2]=ev.color.b; cb.color[3]=ev.color.a;
                ctx->UpdateSubresource(text_cb.Get(), 0, nullptr, &cb, 0, 0);
                UINT stride = 16, off = 0;
                ctx->IASetInputLayout(quad_il.Get());
                ctx->IASetVertexBuffers(0, 1, text_vb.GetAddressOf(), &stride, &off);
                ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                ctx->VSSetShader(text_vs.Get(), nullptr, 0);
                ctx->VSSetConstantBuffers(0, 1, text_cb.GetAddressOf());
                ctx->PSSetShader(text_ps.Get(), nullptr, 0);
                ctx->PSSetConstantBuffers(0, 1, text_cb.GetAddressOf());
                ctx->PSSetShaderResources(0, 1, df->srv.GetAddressOf());
                ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());
                ctx->Draw((UINT)(verts.size() / 4), 0);
            }
        }

        // Copy RT -> staging and stream to FFmpeg
        ctx->CopyResource(staging.Get(), rt_tex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            size_t row_bytes = static_cast<size_t>(out_w) * 4;
            if (mapped.RowPitch == row_bytes) {
                if (!encoder.write_frame(static_cast<const unsigned char*>(mapped.pData), row_bytes * out_h)) write_ok = false;
            } else {
                for (int y = 0; y < out_h; ++y) {
                    std::memcpy(frame_buf.data() + y * row_bytes,
                                static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch, row_bytes);
                }
                if (!encoder.write_frame(frame_buf.data(), frame_buf.size())) write_ok = false;
            }
            ctx->Unmap(staging.Get(), 0);
        } else {
            write_ok = false;
        }

        if (!cfg.json_output && (frame % std::max(1, fps / 2) == 0 || frame + 1 == total_frames)) {
            int pct = static_cast<int>(std::round(100.0 * (frame + 1) / total_frames));
            std::cerr << "\r[vcli dx11] Rendering " << (frame + 1) << "/" << total_frames << " (" << pct << "%)" << std::flush;
        }
        if (!write_ok) break;
    }

    bool close_ok = encoder.close();
    auto t1 = std::chrono::steady_clock::now();
    stats.elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    stats.render_fps = (stats.elapsed_sec > 1e-6) ? (total_frames / stats.elapsed_sec) : 0.0;
    if (!cfg.json_output) std::cerr << "\n";
    if (!write_ok || !close_ok) {
        stats.error_message = "FFmpeg encoding failed during DX11 render.";
        return stats;
    }
    stats.ok = true;
    return stats;
}

} // namespace lv

#endif // _WIN32
