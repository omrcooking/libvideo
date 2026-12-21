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
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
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

int dx12_even(int v) {
    v = std::max(16, v);
    return (v % 2 == 0) ? v : (v + 1);
}

UINT align256(UINT v) {
    return (v + 255u) & ~255u;
}

std::string w2u8(const wchar_t* ws) {
    if (!ws || !*ws) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), len, nullptr, nullptr);
    return out;
}

void anchor_center_12(Anchor anchor, float x, float y, float w, float h, float& cx, float& cy) {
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

void build_ortho_12(float* m, int w, int h) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0]  =  2.0f / static_cast<float>(w);
    m[5]  = -2.0f / static_cast<float>(h);
    m[10] =  1.0f;
    m[12] = -1.0f;
    m[13] =  1.0f;
    m[15] =  1.0f;
}

m3d::Mat4 perspective_12(float fov_deg, float aspect, float zn, float zf) {
    float f = 1.0f / std::tan((fov_deg * kPi / 180.0f) * 0.5f);
    m3d::Mat4 r;
    r.m[0]  = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5]  = f;
    r.m[10] = zf / (zn - zf);
    r.m[11] = -1.0f;
    r.m[14] = (zn * zf) / (zn - zf);
    return r;
}

bool compile_hlsl_12(const char* src, const char* entry, const char* profile, ComPtr<ID3DBlob>& blob, const char* label) {
    ComPtr<ID3DBlob> err;
    HRESULT hr = D3DCompile(src, std::strlen(src), label, nullptr, nullptr, entry, profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (FAILED(hr)) {
        std::cerr << "[vcli dx12] HLSL compile failed (" << label << "): "
                  << (err ? static_cast<const char*>(err->GetBufferPointer()) : "unknown") << "\n";
        return false;
    }
    return true;
}

void barrier_12(ID3D12GraphicsCommandList* cl, ID3D12Resource* res,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    cl->ResourceBarrier(1, &b);
}

ComPtr<ID3D12Resource> make_upload_buf(ID3D12Device* dev, UINT64 size, const void* init_data = nullptr) {
    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_UNKNOWN;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> res;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&res)))) {
        return nullptr;
    }
    if (init_data) {
        void* p = nullptr;
        if (SUCCEEDED(res->Map(0, nullptr, &p))) {
            std::memcpy(p, init_data, static_cast<size_t>(size));
            res->Unmap(0, nullptr);
        }
    }
    return res;
}

struct FontGlyph12 {
    float u0=0,v0=0,u1=0,v1=0,w=0,h=0,ox=0,oy=0,adv=0;
};

struct CpuFont12 {
    bool valid = false;
    float bake_size = 64.0f, scale = 1.0f, ascent = 0.0f;
    std::vector<unsigned char> ttf, pixels;
    stbtt_fontinfo info = {};
    int aw = 1024, ah = 1024, px = 2, py = 2, rh = 0;
    std::unordered_map<uint32_t, FontGlyph12> glyphs;

    bool load(const std::string& path, float size = 64.0f) {
        std::string p = path.empty() ? FontAtlas::find_system_font() : path;
        if (p.empty() || !fs::exists(p)) return false;
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs) return false;
        ifs.seekg(0, std::ios::end); auto sz = ifs.tellg(); if (sz <= 0) return false;
        ifs.seekg(0, std::ios::beg);
        ttf.resize((size_t)sz); ifs.read((char*)ttf.data(), sz);
        int off = stbtt_GetFontOffsetForIndex(ttf.data(), 0);
        if (off < 0 || !stbtt_InitFont(&info, ttf.data(), off)) return false;
        bake_size = size; scale = stbtt_ScaleForPixelHeight(&info, bake_size);
        int a=0,d=0,lg=0; stbtt_GetFontVMetrics(&info, &a, &d, &lg);
        ascent = a * scale;
        pixels.assign((size_t)(aw * ah), 0);
        valid = true;
        for (uint32_t cp = 32; cp <= 126; ++cp) ensure(cp);
        const uint32_t tr[] = {0x00C7,0x00E7,0x011E,0x011F,0x0130,0x0131,0x00D6,0x00F6,0x015E,0x015F,0x00DC,0x00FC,0x2022,0x2013,0x2014,0x2026};
        for (uint32_t cp : tr) ensure(cp);
        return true;
    }

    const FontGlyph12& ensure(uint32_t cp) {
        auto it = glyphs.find(cp);
        if (it != glyphs.end()) return it->second;
        int gi = stbtt_FindGlyphIndex(&info, (int)cp), adv=0, lsb=0;
        stbtt_GetGlyphHMetrics(&info, gi, &adv, &lsb);
        int x0=0,y0=0,x1=0,y1=0;
        stbtt_GetGlyphBitmapBox(&info, gi, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        FontGlyph12 g; g.adv = adv * scale; g.ox = (float)x0; g.oy = (float)y0; g.w = (float)gw; g.h = (float)gh;
        if (gw > 0 && gh > 0) {
            if (px + gw + 2 >= aw) { px = 2; py += rh + 2; rh = 0; }
            if (py + gh + 2 < ah) {
                stbtt_MakeGlyphBitmap(&info, pixels.data() + py * aw + px, gw, gh, aw, scale, scale, gi);
                g.u0=(float)px/aw; g.v0=(float)py/ah; g.u1=(float)(px+gw)/aw; g.v1=(float)(py+gh)/ah;
                px += gw + 2; rh = std::max(rh, gh);
            }
        }
        return glyphs.emplace(cp, g).first->second;
    }

    float measure_line(const std::string& s, float fsize) {
        float sc = fsize / bake_size, w = 0; size_t i = 0;
        while (i < s.size()) w += ensure(FontAtlas::next_utf8(s, i)).adv * sc;
        return w;
    }

    std::vector<std::string> wrap_text(const std::string& text, float fsize, float max_w) {
        std::vector<std::string> lines;
        std::istringstream iss(text); std::string raw;
        while (std::getline(iss, raw)) {
            if (!raw.empty() && raw.back() == '\r') raw.pop_back();
            if (max_w <= 0 || measure_line(raw, fsize) <= max_w) { lines.push_back(raw); continue; }
            std::istringstream ws(raw); std::string word, cur;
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

struct Mesh12 {
    ComPtr<ID3D12Resource> vb;
    ComPtr<ID3D12Resource> ib;
    D3D12_VERTEX_BUFFER_VIEW vbv = {};
    D3D12_INDEX_BUFFER_VIEW ibv = {};
    UINT index_count = 0;
};

struct Tex12 {
    ComPtr<ID3D12Resource> tex;
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu = {};
    int w = 0, h = 0;
};

struct Font12 {
    CpuFont12 cpu;
    ComPtr<ID3D12Resource> tex;
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu = {};
};

} // namespace

BuildStats run_render_dx12(const Project& project, const BuildConfig& cfg) {
    BuildStats stats;
    stats.backend_requested = backend_to_string(cfg.backend);
    stats.backend_active = "dx12";
    stats.backend_fallback = false;

    if (!FFmpegEncoder::is_ffmpeg_available()) {
        stats.error_message = "ffmpeg not found in PATH.";
        return stats;
    }

    int base_w = (cfg.width_override > 0) ? cfg.width_override : project.width;
    int base_h = (cfg.height_override > 0) ? cfg.height_override : project.height;
    int out_w = dx12_even(static_cast<int>(std::round(base_w * cfg.scale)));
    int out_h = dx12_even(static_cast<int>(std::round(base_h * cfg.scale)));
    int fps = std::max(1, (cfg.fps_override > 0) ? cfg.fps_override : project.fps);
    int total_frames = std::max(1, static_cast<int>(std::round(project.duration * fps)));

    stats.width = out_w; stats.height = out_h; stats.fps = fps; stats.frames = total_frames;
    stats.output_path = cfg.output_path;

    // 1. DXGI Factory & Hardware Adapter
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        stats.error_message = "CreateDXGIFactory1 failed.";
        return stats;
    }

    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> dev;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc = {};
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) { adapter.Reset(); continue; }
        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
            stats.gl_renderer = w2u8(desc.Description) + " (Direct3D 12)";
            break;
        }
        adapter.Reset();
    }
    if (!dev) {
        stats.error_message = "D3D12CreateDevice failed (no compatible Direct3D 12 GPU found).";
        return stats;
    }

    // 2. Command Queue, Allocator, List, Fence
    D3D12_COMMAND_QUEUE_DESC qd = {};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cl;
    ComPtr<ID3D12Fence> fence;
    if (FAILED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue))) ||
        FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
        FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cl))) ||
        FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
        stats.error_message = "Failed to create DX12 command objects.";
        return stats;
    }
    HANDLE fence_event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    UINT64 fence_val = 0;

    auto wait_gpu = [&]() {
        ++fence_val;
        queue->Signal(fence.Get(), fence_val);
        if (fence->GetCompletedValue() < fence_val) {
            fence->SetEventOnCompletion(fence_val, fence_event);
            WaitForSingleObject(fence_event, INFINITE);
        }
    };

    // 3. Descriptor Heaps (RTV, DSV, SRV shader-visible)
    D3D12_DESCRIPTOR_HEAP_DESC rtv_hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    D3D12_DESCRIPTOR_HEAP_DESC dsv_hd = {D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    D3D12_DESCRIPTOR_HEAP_DESC srv_hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    ComPtr<ID3D12DescriptorHeap> rtv_heap, dsv_heap, srv_heap;
    dev->CreateDescriptorHeap(&rtv_hd, IID_PPV_ARGS(&rtv_heap));
    dev->CreateDescriptorHeap(&dsv_hd, IID_PPV_ARGS(&dsv_heap));
    dev->CreateDescriptorHeap(&srv_hd, IID_PPV_ARGS(&srv_heap));
    UINT srv_inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    UINT next_srv_idx = 0;

    // 4. Offscreen Render Target (RGBA8), Depth Buffer (D24S8), Readback Buffer
    D3D12_HEAP_PROPERTIES hp_def = {}; hp_def.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rt_desc = {};
    rt_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rt_desc.Width = out_w; rt_desc.Height = out_h;
    rt_desc.DepthOrArraySize = 1; rt_desc.MipLevels = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE rt_cv = {};
    rt_cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_cv.Color[0] = project.background.r; rt_cv.Color[1] = project.background.g;
    rt_cv.Color[2] = project.background.b; rt_cv.Color[3] = project.background.a;

    ComPtr<ID3D12Resource> rt_tex;
    if (FAILED(dev->CreateCommittedResource(&hp_def, D3D12_HEAP_FLAG_NONE, &rt_desc,
                                            D3D12_RESOURCE_STATE_RENDER_TARGET, &rt_cv, IID_PPV_ARGS(&rt_tex)))) {
        stats.error_message = "Failed to create DX12 render target texture.";
        return stats;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle = rtv_heap->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(rt_tex.Get(), nullptr, rtv_handle);

    D3D12_RESOURCE_DESC ds_desc = rt_desc;
    ds_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ds_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE ds_cv = {};
    ds_cv.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; ds_cv.DepthStencil.Depth = 1.0f;
    ComPtr<ID3D12Resource> ds_tex;
    dev->CreateCommittedResource(&hp_def, D3D12_HEAP_FLAG_NONE, &ds_desc,
                                 D3D12_RESOURCE_STATE_DEPTH_WRITE, &ds_cv, IID_PPV_ARGS(&ds_tex));
    D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle = dsv_heap->GetCPUDescriptorHandleForHeapStart();
    dev->CreateDepthStencilView(ds_tex.Get(), nullptr, dsv_handle);

    UINT row_pitch = align256(static_cast<UINT>(out_w) * 4u);
    UINT64 rb_size = static_cast<UINT64>(row_pitch) * static_cast<UINT64>(out_h);
    D3D12_HEAP_PROPERTIES hp_rb = {}; hp_rb.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rb_desc = {};
    rb_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rb_desc.Width = rb_size; rb_desc.Height = 1; rb_desc.DepthOrArraySize = 1; rb_desc.MipLevels = 1;
    rb_desc.SampleDesc.Count = 1; rb_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> readback;
    dev->CreateCommittedResource(&hp_rb, D3D12_HEAP_FLAG_NONE, &rb_desc,
                                 D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));

    // 5. Root Signature (slot 0: CBV b0, slot 1: SRV table t0, static sampler s0)
    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;

    D3D12_ROOT_PARAMETER params[2] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC samp = {};
    samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samp.AddressU = samp.AddressV = samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    samp.MaxLOD = D3D12_FLOAT32_MAX;

    D3D12_ROOT_SIGNATURE_DESC rs_desc = {};
    rs_desc.NumParameters = 2; rs_desc.pParameters = params;
    rs_desc.NumStaticSamplers = 1; rs_desc.pStaticSamplers = &samp;
    rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> rs_blob, rs_err;
    if (FAILED(D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &rs_blob, &rs_err))) {
        stats.error_message = "D3D12SerializeRootSignature failed.";
        return stats;
    }
    ComPtr<ID3D12RootSignature> root_sig;
    dev->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(), IID_PPV_ARGS(&root_sig));

    // 6. Compile HLSL Shaders & Create Pipeline State Objects (PSOs)
    ComPtr<ID3DBlob> qvs_b, sps_b, ips_b, tvs_b, tps_b, mvs_b, mps_b;
    if (!compile_hlsl_12(hlsl::kQuadVS, "main", "vs_5_0", qvs_b, "quad_vs") ||
        !compile_hlsl_12(hlsl::kShapePS, "main", "ps_5_0", sps_b, "shape_ps") ||
        !compile_hlsl_12(hlsl::kImagePS, "main", "ps_5_0", ips_b, "image_ps") ||
        !compile_hlsl_12(hlsl::kTextVS, "main", "vs_5_0", tvs_b, "text_vs") ||
        !compile_hlsl_12(hlsl::kTextPS, "main", "ps_5_0", tps_b, "text_ps") ||
        !compile_hlsl_12(hlsl::kMesh3DVS, "main", "vs_5_0", mvs_b, "mesh_vs") ||
        !compile_hlsl_12(hlsl::kMesh3DPS, "main", "ps_5_0", mps_b, "mesh_ps")) {
        stats.error_message = "HLSL shader compilation failed on DX12.";
        return stats;
    }

    D3D12_INPUT_ELEMENT_DESC q_il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    D3D12_INPUT_ELEMENT_DESC m_il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };

    auto make_pso = [&](ID3DBlob* vs, ID3DBlob* ps, const D3D12_INPUT_ELEMENT_DESC* il, UINT il_count,
                        bool depth_on, bool wire, bool depth_write = true, bool additive = false) -> ComPtr<ID3D12PipelineState> {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {};
        p.pRootSignature = root_sig.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.InputLayout = {il, il_count};
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        p.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.RasterizerState.FillMode = wire ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = additive ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        p.DepthStencilState.DepthEnable = depth_on ? TRUE : FALSE;
        p.DepthStencilState.DepthWriteMask = (depth_on && depth_write) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        auto& rt = p.BlendState.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = additive ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE;
        rt.DestBlendAlpha = additive ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        ComPtr<ID3D12PipelineState> pso;
        dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso));
        return pso;
    };

    auto pso_shape     = make_pso(qvs_b.Get(), sps_b.Get(), q_il, 2, false, false);
    auto pso_image     = make_pso(qvs_b.Get(), ips_b.Get(), q_il, 2, false, false);
    auto pso_text      = make_pso(tvs_b.Get(), tps_b.Get(), q_il, 2, false, false);
    auto pso_3d_solid  = make_pso(mvs_b.Get(), mps_b.Get(), m_il, 3, true,  false, true,  false);
    auto pso_3d_wire   = make_pso(mvs_b.Get(), mps_b.Get(), m_il, 3, true,  true,  true,  false);
    auto pso_3d_glow   = make_pso(mvs_b.Get(), mps_b.Get(), m_il, 3, true,  false, false, true);

    // 7. Static quad VB + persistent constant buffer ring (4 MB per frame, plenty for 1000+ draw calls!)
    const float qv[] = {
        -0.5f,-0.5f,0,0,  0.5f,-0.5f,1,0,  0.5f,0.5f,1,1,
        -0.5f,-0.5f,0,0,  0.5f, 0.5f,1,1, -0.5f,0.5f,0,1
    };
    auto quad_vb = make_upload_buf(dev.Get(), sizeof(qv), qv);
    D3D12_VERTEX_BUFFER_VIEW quad_vbv = {quad_vb->GetGPUVirtualAddress(), sizeof(qv), 16};

    const UINT cb_ring_size = 4u * 1024u * 1024u;
    auto cb_ring = make_upload_buf(dev.Get(), cb_ring_size);
    unsigned char* cb_mapped = nullptr;
    cb_ring->Map(0, nullptr, reinterpret_cast<void**>(&cb_mapped));
    D3D12_GPU_VIRTUAL_ADDRESS cb_gpu_base = cb_ring->GetGPUVirtualAddress();
    UINT cb_cursor = 0;

    auto alloc_cb = [&](const void* data, UINT size) -> D3D12_GPU_VIRTUAL_ADDRESS {
        UINT aligned = align256(size);
        if (cb_cursor + aligned > cb_ring_size) cb_cursor = 0;
        std::memcpy(cb_mapped + cb_cursor, data, size);
        D3D12_GPU_VIRTUAL_ADDRESS addr = cb_gpu_base + cb_cursor;
        cb_cursor += aligned;
        return addr;
    };

    // Dynamic text vertex buffer (4 MB)
    const UINT text_vb_size = 4u * 1024u * 1024u;
    auto text_vb = make_upload_buf(dev.Get(), text_vb_size);
    unsigned char* text_vb_mapped = nullptr;
    text_vb->Map(0, nullptr, reinterpret_cast<void**>(&text_vb_mapped));
    D3D12_GPU_VIRTUAL_ADDRESS text_vb_gpu = text_vb->GetGPUVirtualAddress();
    UINT text_vb_cursor = 0;

    // Upload helper for textures (runs once per asset during preload)
    auto upload_tex2d = [&](const void* pixels, int w, int h, int bpp, DXGI_FORMAT fmt,
                            ComPtr<ID3D12Resource>& out_tex, D3D12_GPU_DESCRIPTOR_HANDLE& out_srv) {
        if (next_srv_idx >= 64) return;
        D3D12_RESOURCE_DESC td = {};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = w; td.Height = h; td.DepthOrArraySize = 1; td.MipLevels = 1;
        td.Format = fmt; td.SampleDesc.Count = 1;
        dev->CreateCommittedResource(&hp_def, D3D12_HEAP_FLAG_NONE, &td,
                                     D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&out_tex));
        UINT pitch = align256(static_cast<UINT>(w * bpp));
        UINT64 up_sz = static_cast<UINT64>(pitch) * static_cast<UINT64>(h);
        auto up = make_upload_buf(dev.Get(), up_sz);
        unsigned char* p = nullptr;
        up->Map(0, nullptr, reinterpret_cast<void**>(&p));
        for (int y = 0; y < h; ++y) {
            std::memcpy(p + y * pitch, static_cast<const unsigned char*>(pixels) + y * (w * bpp), static_cast<size_t>(w * bpp));
        }
        up->Unmap(0, nullptr);

        D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {};
        dst.pResource = out_tex.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = up.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint.Format = fmt;
        src.PlacedFootprint.Footprint.Width = w;
        src.PlacedFootprint.Footprint.Height = h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = pitch;
        cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        barrier_12(cl.Get(), out_tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

        cl->Close();
        ID3D12CommandList* lists[] = {cl.Get()};
        queue->ExecuteCommandLists(1, lists);
        wait_gpu();
        alloc->Reset();
        cl->Reset(alloc.Get(), nullptr);

        D3D12_CPU_DESCRIPTOR_HANDLE cpu_h = srv_heap->GetCPUDescriptorHandleForHeapStart();
        cpu_h.ptr += static_cast<SIZE_T>(next_srv_idx) * srv_inc;
        out_srv = srv_heap->GetGPUDescriptorHandleForHeapStart();
        out_srv.ptr += static_cast<UINT64>(next_srv_idx) * srv_inc;
        ++next_srv_idx;

        D3D12_SHADER_RESOURCE_VIEW_DESC srvd = {};
        srvd.Format = fmt; srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvd.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(out_tex.Get(), &srvd, cpu_h);
    };

    // Scale 2D coordinates if output resolution differs from .lv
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

    // Preload meshes, images, fonts
    std::unordered_map<std::string, Mesh12> mesh_cache;
    std::unordered_map<std::string, Tex12> img_cache;
    std::unordered_map<std::string, Font12> font_cache;
    std::string sys_font = FontAtlas::find_system_font();

    auto get_mesh = [&](const Element& elem) -> Mesh12* {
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
        Mesh12 m;
        if (!md.vertices.empty() && !md.indices.empty()) {
            UINT vb_bytes = (UINT)(md.vertices.size() * sizeof(Vertex3D));
            UINT ib_bytes = (UINT)(md.indices.size() * sizeof(uint32_t));
            m.vb = make_upload_buf(dev.Get(), vb_bytes, md.vertices.data());
            m.ib = make_upload_buf(dev.Get(), ib_bytes, md.indices.data());
            m.vbv = {m.vb->GetGPUVirtualAddress(), vb_bytes, sizeof(Vertex3D)};
            m.ibv = {m.ib->GetGPUVirtualAddress(), ib_bytes, DXGI_FORMAT_R32_UINT};
            m.index_count = (UINT)md.indices.size();
        }
        return &mesh_cache.emplace(key, std::move(m)).first->second;
    };

    for (const auto& e : rp.elements) {
        if (is_3d_type(e.type)) {
            get_mesh(e);
        } else if (e.type == ElementType::Image && !e.src.empty()) {
            std::string p = resolve_asset_path(rp.base_dir, e.src);
            if (img_cache.find(p) == img_cache.end()) {
                int w=0,h=0,ch=0; stbi_set_flip_vertically_on_load(0);
                unsigned char* px = stbi_load(p.c_str(), &w, &h, &ch, 4);
                Tex12 t;
                if (px) {
                    upload_tex2d(px, w, h, 4, DXGI_FORMAT_R8G8B8A8_UNORM, t.tex, t.srv_gpu);
                    t.w = w; t.h = h;
                    stbi_image_free(px);
                }
                img_cache.emplace(p, std::move(t));
            }
        } else if (e.type == ElementType::Text) {
            std::string fp = e.font.empty() ? (rp.default_font.empty() ? sys_font : resolve_asset_path(rp.base_dir, rp.default_font))
                                            : resolve_asset_path(rp.base_dir, e.font);
            if (font_cache.find(fp) == font_cache.end()) {
                Font12 f;
                if (f.cpu.load(fp, 64.0f)) {
                    upload_tex2d(f.cpu.pixels.data(), f.cpu.aw, f.cpu.ah, 1, DXGI_FORMAT_R8_UNORM, f.tex, f.srv_gpu);
                }
                font_cache.emplace(fp, std::move(f));
            }
        }
    }

    // Close initial upload list
    cl->Close();
    {
        ID3D12CommandList* lists[] = {cl.Get()};
        queue->ExecuteCommandLists(1, lists);
        wait_gpu();
    }

    // Open FFmpeg pipe
    EncodeOptions eopts;
    eopts.output_path = cfg.output_path; eopts.format = cfg.format;
    eopts.width = out_w; eopts.height = out_h; eopts.fps = fps;
    eopts.duration = rp.duration; eopts.hwaccel = cfg.hwaccel;
    eopts.preset = cfg.preset; eopts.crf = cfg.crf; eopts.quiet = cfg.json_output;
    FFmpegEncoder encoder;
    if (!encoder.open(eopts, rp)) {
        CloseHandle(fence_event);
        stats.error_message = "Failed to open FFmpeg encoding pipe.";
        return stats;
    }
    stats.codec = encoder.chosen_codec();

    float ortho[16];
    build_ortho_12(ortho, out_w, out_h);
    std::vector<unsigned char> frame_buf(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4);
    D3D12_VIEWPORT vp = {0, 0, (float)out_w, (float)out_h, 0.0f, 1.0f};
    D3D12_RECT scissor = {0, 0, out_w, out_h};

    auto draw_quad = [&](float cx, float cy, float w, float h, float rot_deg, float radius, int kind,
                         const Color& c1, const Color& c2, float grad_deg, float sw, const Color& sc,
                         float opacity, bool is_img, D3D12_GPU_DESCRIPTOR_HANDLE img_srv) {
        hlsl::QuadCB cb = {};
        std::memcpy(cb.proj, ortho, sizeof(ortho));
        cb.center[0]=cx; cb.center[1]=cy; cb.size[0]=w+2.0f; cb.size[1]=h+2.0f;
        cb.rotation = rot_deg * kPi / 180.0f; cb.radius = radius; cb.shape_kind = kind;
        cb.grad_angle = grad_deg * kPi / 180.0f;
        cb.color1[0]=c1.r; cb.color1[1]=c1.g; cb.color1[2]=c1.b; cb.color1[3]=c1.a;
        cb.color2[0]=c2.r; cb.color2[1]=c2.g; cb.color2[2]=c2.b; cb.color2[3]=c2.a;
        cb.stroke_color[0]=sc.r; cb.stroke_color[1]=sc.g; cb.stroke_color[2]=sc.b; cb.stroke_color[3]=sc.a;
        cb.stroke_width = sw; cb.opacity = opacity;
        cb.uv_rect[0]=0; cb.uv_rect[1]=0; cb.uv_rect[2]=1; cb.uv_rect[3]=1;
        cl->SetPipelineState(is_img ? pso_image.Get() : pso_shape.Get());
        cl->SetGraphicsRootConstantBufferView(0, alloc_cb(&cb, sizeof(cb)));
        if (is_img) cl->SetGraphicsRootDescriptorTable(1, img_srv);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->IASetVertexBuffers(0, 1, &quad_vbv);
        cl->DrawInstanced(6, 1, 0, 0);
    };

    auto t0 = std::chrono::steady_clock::now();
    bool write_ok = true;

    for (int frame = 0; frame < total_frames; ++frame) {
        double time_sec = static_cast<double>(frame) / static_cast<double>(fps);
        cb_cursor = 0;
        text_vb_cursor = 0;

        alloc->Reset();
        cl->Reset(alloc.Get(), nullptr);

        ID3D12DescriptorHeap* heaps[] = {srv_heap.Get()};
        cl->SetDescriptorHeaps(1, heaps);
        cl->SetGraphicsRootSignature(root_sig.Get());
        cl->RSSetViewports(1, &vp);
        cl->RSSetScissorRects(1, &scissor);
        cl->OMSetRenderTargets(1, &rtv_handle, FALSE, &dsv_handle);

        float clear_col[4] = {rp.background.r, rp.background.g, rp.background.b, rp.background.a};
        cl->ClearRenderTargetView(rtv_handle, clear_col, 0, nullptr);
        cl->ClearDepthStencilView(dsv_handle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        // Background gradient
        if (rp.background2.has_value()) {
            draw_quad(out_w*0.5f, out_h*0.5f, (float)out_w, (float)out_h, 0, 0, 0,
                      rp.background, *rp.background2, rp.background_angle, 0, rp.background, 1.0f, false, {});
        }

        // Pass 1: 3D
        EvaluatedCamera cam = evaluate_camera(rp.camera, time_sec);
        float aspect = (float)out_w / std::max(1.0f, (float)out_h);
        m3d::Mat4 vp3d = m3d::Mat4::multiply(perspective_12(cam.fov, aspect, cam.near_plane, cam.far_plane),
                                             m3d::Mat4::look_at(cam.pos, cam.target, cam.up));
        // Pass 1a: Opaque 3D meshes (depth write ON)
        // Pass 1b: Translucent / additive 3D glow halos & light cones (depth write OFF, back-face culled)
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& elem : rp.elements) {
                if (!is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
                EvaluatedElement ev = evaluate_element(elem, time_sec);
                if (ev.opacity <= 0.001f) continue;
                bool is_glow = (ev.opacity < 0.85f && !elem.wireframe);
                if ((pass == 0 && is_glow) || (pass == 1 && !is_glow)) continue;
                Mesh12* m = get_mesh(elem);
                if (!m || m->index_count == 0) continue;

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
                cl->SetPipelineState(elem.wireframe ? pso_3d_wire.Get() : (is_glow ? pso_3d_glow.Get() : pso_3d_solid.Get()));
                cl->SetGraphicsRootConstantBufferView(0, alloc_cb(&cb, sizeof(cb)));
                cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                cl->IASetVertexBuffers(0, 1, &m->vbv);
                cl->IASetIndexBuffer(&m->ibv);
                cl->DrawIndexedInstanced(m->index_count, 1, 0, 0, 0);
            }
        }

        // Pass 2: 2D overlays
        for (const auto& elem : rp.elements) {
            if (is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;

            if (elem.type == ElementType::Rect || elem.type == ElementType::RoundedRect) {
                float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                anchor_center_12(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                          ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                          ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity, false, {});
            } else if (elem.type == ElementType::Circle) {
                float d = ev.r * 2.0f * ev.scale, cx=0, cy=0;
                anchor_center_12(elem.anchor, ev.x, ev.y, d, d, cx, cy);
                draw_quad(cx, cy, d, d, ev.rotation, 0.0f, 1,
                          ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                          ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity, false, {});
            } else if (elem.type == ElementType::Line) {
                float dx = ev.x2 - ev.x, dy = ev.y2 - ev.y, len = std::sqrt(dx*dx+dy*dy);
                if (len >= 0.1f) {
                    float t = std::max(1.0f, ev.stroke_width > 0 ? ev.stroke_width : 4.0f) * ev.scale;
                    draw_quad((ev.x+ev.x2)*0.5f, (ev.y+ev.y2)*0.5f, len, t, std::atan2(dy,dx)*180.0f/kPi, t*0.5f, 0,
                              ev.color, ev.color, 0, 0, ev.color, ev.opacity, false, {});
                }
            } else if (elem.type == ElementType::Image && !elem.src.empty()) {
                auto it = img_cache.find(resolve_asset_path(rp.base_dir, elem.src));
                if (it == img_cache.end() || !it->second.tex) continue;
                float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                anchor_center_12(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                          ev.color, ev.color, 0, 0, ev.color, ev.opacity, true, it->second.srv_gpu);
            } else if (elem.type == ElementType::Text && !elem.text.empty()) {
                std::string fp = elem.font.empty() ? (rp.default_font.empty() ? sys_font : resolve_asset_path(rp.base_dir, rp.default_font))
                                                   : resolve_asset_path(rp.base_dir, elem.font);
                auto it = font_cache.find(fp);
                if (it == font_cache.end() || !it->second.cpu.valid) continue;
                auto& f = it->second;
                float fsize = ev.font_size * ev.scale;
                float s = fsize / f.cpu.bake_size;
                float lstep = fsize * elem.line_height;
                auto lines = f.cpu.wrap_text(elem.text, fsize, elem.max_width > 0 ? elem.max_width * ev.scale : 0.0f);
                float max_lw = 0; std::vector<float> lws;
                for (auto& ln : lines) { float lw = f.cpu.measure_line(ln, fsize); lws.push_back(lw); max_lw = std::max(max_lw, lw); }
                float total_h = lines.size() * lstep;
                float sx = ev.x, sy = ev.y;
                if (elem.anchor == Anchor::TopCenter || elem.anchor == Anchor::Center || elem.anchor == Anchor::BottomCenter) sx -= max_lw * 0.5f;
                else if (elem.anchor == Anchor::TopRight || elem.anchor == Anchor::CenterRight || elem.anchor == Anchor::BottomRight) sx -= max_lw;
                if (elem.anchor == Anchor::CenterLeft || elem.anchor == Anchor::Center || elem.anchor == Anchor::CenterRight) sy -= total_h * 0.5f;
                else if (elem.anchor == Anchor::BottomLeft || elem.anchor == Anchor::BottomCenter || elem.anchor == Anchor::BottomRight) sy -= total_h;
                std::vector<float> verts;
                float by = sy + f.cpu.ascent * s;
                for (size_t li = 0; li < lines.size(); ++li) {
                    float px = sx;
                    if (elem.align == Align::Center) px += (max_lw - lws[li]) * 0.5f;
                    else if (elem.align == Align::Right) px += (max_lw - lws[li]);
                    size_t i = 0;
                    while (i < lines[li].size()) {
                        const auto& g = f.cpu.ensure(FontAtlas::next_utf8(lines[li], i));
                        if (g.w > 0 && g.h > 0) {
                            float x0 = px + g.ox * s, y0 = by + g.oy * s, x1 = x0 + g.w * s, y1 = y0 + g.h * s;
                            float q[] = {x0,y0,g.u0,g.v0, x1,y0,g.u1,g.v0, x1,y1,g.u1,g.v1, x0,y0,g.u0,g.v0, x1,y1,g.u1,g.v1, x0,y1,g.u0,g.v1};
                            verts.insert(verts.end(), std::begin(q), std::end(q));
                        }
                        px += g.adv * s;
                    }
                    by += lstep;
                }
                if (verts.empty()) continue;
                UINT vbytes = (UINT)(verts.size() * sizeof(float));
                if (text_vb_cursor + vbytes > text_vb_size) continue;
                std::memcpy(text_vb_mapped + text_vb_cursor, verts.data(), vbytes);
                D3D12_VERTEX_BUFFER_VIEW tvbv = {text_vb_gpu + text_vb_cursor, vbytes, 16};
                text_vb_cursor += (vbytes + 15u) & ~15u;

                hlsl::TextCB cb = {};
                std::memcpy(cb.proj, ortho, sizeof(ortho));
                cb.pivot[0]=sx+max_lw*0.5f; cb.pivot[1]=sy+total_h*0.5f;
                cb.rotation = ev.rotation * kPi / 180.0f; cb.opacity = ev.opacity;
                cb.color[0]=ev.color.r; cb.color[1]=ev.color.g; cb.color[2]=ev.color.b; cb.color[3]=ev.color.a;
                cl->SetPipelineState(pso_text.Get());
                cl->SetGraphicsRootConstantBufferView(0, alloc_cb(&cb, sizeof(cb)));
                cl->SetGraphicsRootDescriptorTable(1, f.srv_gpu);
                cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                cl->IASetVertexBuffers(0, 1, &tvbv);
                cl->DrawInstanced((UINT)(verts.size() / 4), 1, 0, 0);
            }
        }

        // Copy RT -> Readback buffer
        barrier_12(cl.Get(), rt_tex.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION src_loc = {}, dst_loc = {};
        src_loc.pResource = rt_tex.Get(); src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.pResource = readback.Get(); dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst_loc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        dst_loc.PlacedFootprint.Footprint.Width = out_w;
        dst_loc.PlacedFootprint.Footprint.Height = out_h;
        dst_loc.PlacedFootprint.Footprint.Depth = 1;
        dst_loc.PlacedFootprint.Footprint.RowPitch = row_pitch;
        cl->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
        barrier_12(cl.Get(), rt_tex.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);

        cl->Close();
        ID3D12CommandList* lists[] = {cl.Get()};
        queue->ExecuteCommandLists(1, lists);
        wait_gpu();

        void* ptr = nullptr;
        D3D12_RANGE range_r = {0, static_cast<SIZE_T>(rb_size)};
        if (SUCCEEDED(readback->Map(0, &range_r, &ptr))) {
            size_t tight = static_cast<size_t>(out_w) * 4;
            if (row_pitch == tight) {
                if (!encoder.write_frame(static_cast<const unsigned char*>(ptr), tight * out_h)) write_ok = false;
            } else {
                for (int y = 0; y < out_h; ++y) {
                    std::memcpy(frame_buf.data() + y * tight,
                                static_cast<const unsigned char*>(ptr) + static_cast<size_t>(y) * row_pitch, tight);
                }
                if (!encoder.write_frame(frame_buf.data(), frame_buf.size())) write_ok = false;
            }
            D3D12_RANGE range_w = {0, 0};
            readback->Unmap(0, &range_w);
        } else {
            write_ok = false;
        }

        if (!cfg.json_output && (frame % std::max(1, fps / 2) == 0 || frame + 1 == total_frames)) {
            int pct = static_cast<int>(std::round(100.0 * (frame + 1) / total_frames));
            std::cerr << "\r[vcli dx12] Rendering " << (frame + 1) << "/" << total_frames << " (" << pct << "%)" << std::flush;
        }
        if (!write_ok) break;
    }

    cb_ring->Unmap(0, nullptr);
    text_vb->Unmap(0, nullptr);
    CloseHandle(fence_event);

    bool close_ok = encoder.close();
    auto t1 = std::chrono::steady_clock::now();
    stats.elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    stats.render_fps = (stats.elapsed_sec > 1e-6) ? (total_frames / stats.elapsed_sec) : 0.0;
    if (!cfg.json_output) std::cerr << "\n";
    if (!write_ok || !close_ok) {
        stats.error_message = "FFmpeg encoding failed during DX12 render.";
        return stats;
    }
    stats.ok = true;
    return stats;
}

} // namespace lv

#endif // _WIN32
