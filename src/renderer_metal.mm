#if defined(__APPLE__) && defined(LV_ENABLE_METAL)

#include "renderer_metal.hpp"

#include "encoder.hpp"
#include "font_atlas.hpp"
#include "math3d.hpp"
#include "mesh3d.hpp"
#include "scene.hpp"

#include "../third_party/stb_truetype.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace lv {

namespace {

constexpr float kPi = 3.14159265358979323846f;

static NSString* const kMetalShaders = @R"MSL(
#include <metal_stdlib>
using namespace metal;

struct QuadUniforms {
    float4x4 uProj;
    float2   uCenter;
    float2   uSize;
    float    uRotation;
    float    uRadius;
    int      uShapeKind;
    float    uGradAngle;
    float4   uColor1;
    float4   uColor2;
    float4   uStrokeColor;
    float    uStrokeWidth;
    float    uOpacity;
    float2   _pad0;
    float4   uUVRect;
};

struct Vertex2D {
    float2 pos [[attribute(0)]];
    float2 uv  [[attribute(1)]];
};

struct QuadOut {
    float4 pos   [[position]];
    float2 uv;
    float2 local;
};

vertex QuadOut quad_vs(Vertex2D in [[stage_in]], constant QuadUniforms& u [[buffer(1)]]) {
    float2 scaled = in.pos * u.uSize;
    float c = cos(u.uRotation);
    float s = sin(u.uRotation);
    float2 rot = float2(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
    QuadOut out;
    out.pos = u.uProj * float4(u.uCenter + rot, 0.0, 1.0);
    out.uv = in.uv;
    out.local = scaled;
    return out;
}

static float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

static float sdEllipseSimple(float2 p, float2 r) {
    float k0 = length(p / r);
    float k1 = length(p / (r * r));
    return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

fragment float4 shape_fs(QuadOut in [[stage_in]], constant QuadUniforms& u [[buffer(1)]]) {
    float2 halfSize = u.uSize * 0.5;
    float d = (u.uShapeKind == 1)
        ? sdEllipseSimple(in.local, max(halfSize - 0.5, float2(0.5)))
        : sdRoundedBox(in.local, halfSize - 0.5, clamp(u.uRadius, 0.0, min(halfSize.x, halfSize.y)));
    float aa = max(fwidth(d), 0.75);
    float outerAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
    float2 dir = float2(cos(u.uGradAngle), sin(u.uGradAngle));
    float t = clamp(dot(in.uv - 0.5, dir) + 0.5, 0.0, 1.0);
    float4 col = mix(u.uColor1, u.uColor2, t);
    if (u.uStrokeWidth > 0.0) {
        float strokeMix = smoothstep(-u.uStrokeWidth - aa * 0.5, -u.uStrokeWidth + aa * 0.5, d);
        col = mix(col, u.uStrokeColor, strokeMix);
    }
    float finalA = col.a * outerAlpha * u.uOpacity;
    if (finalA <= 0.001) discard_fragment();
    return float4(col.rgb, finalA);
}

struct TextUniforms {
    float4x4 uProj;
    float2   uPivot;
    float    uRotation;
    float    uOpacity;
    float4   uColor;
};

struct TextOut {
    float4 pos [[position]];
    float2 uv;
};

vertex TextOut text_vs(Vertex2D in [[stage_in]], constant TextUniforms& u [[buffer(1)]]) {
    float2 d = in.pos - u.uPivot;
    float c = cos(u.uRotation);
    float s = sin(u.uRotation);
    float2 r = float2(d.x * c - d.y * s, d.x * s + d.y * c) + u.uPivot;
    TextOut out;
    out.pos = u.uProj * float4(r, 0.0, 1.0);
    out.uv = in.uv;
    return out;
}

fragment float4 text_fs(TextOut in [[stage_in]],
                        constant TextUniforms& u [[buffer(1)]],
                        texture2d<float> atlas [[texture(0)]],
                        sampler samp [[sampler(0)]]) {
    float alpha = atlas.sample(samp, in.uv).r;
    float a = alpha * u.uColor.a * u.uOpacity;
    if (a <= 0.002) discard_fragment();
    return float4(u.uColor.rgb, a);
}

struct Vertex3DIn {
    float3 pos  [[attribute(0)]];
    float3 norm [[attribute(1)]];
    float2 uv   [[attribute(2)]];
};

struct MeshUniforms {
    float4x4 uModel;
    float4x4 uViewProj;
    float4   uCamPosAndAmbient;
    float4   uAlbedo;
    float4   uMatParams;
    float4   uEmissive;
    float4   uLightPos[4];
    float4   uLightColor[4];
};

struct MeshOut {
    float4 pos [[position]];
    float3 worldPos;
    float3 normal;
    float2 uv;
};

vertex MeshOut mesh3d_vs(Vertex3DIn in [[stage_in]], constant MeshUniforms& u [[buffer(1)]]) {
    float4 wp = u.uModel * float4(in.pos, 1.0);
    MeshOut out;
    out.worldPos = wp.xyz;
    out.normal = float3x3(u.uModel[0].xyz, u.uModel[1].xyz, u.uModel[2].xyz) * in.norm;
    out.uv = in.uv;
    out.pos = u.uViewProj * wp;
    return out;
}

fragment float4 mesh3d_fs(MeshOut in [[stage_in]],
                          bool isFront [[front_facing]],
                          constant MeshUniforms& u [[buffer(1)]]) {
    float3 N = normalize(in.normal);
    if (!isFront) N = -N;
    float3 V = normalize(u.uCamPosAndAmbient.xyz - in.worldPos);
    float3 base = u.uAlbedo.rgb;
    float ambient = u.uCamPosAndAmbient.w;
    float metallic = u.uMatParams.x;
    float roughness = u.uMatParams.y;
    float opacity = u.uMatParams.z;
    int lightCount = int(u.uMatParams.w);

    float3 color = base * ambient;
    float shininess = mix(180.0, 6.0, roughness * roughness);
    float3 specTint = mix(float3(0.06), base, metallic);
    float3 diffScale = base * (1.0 - metallic * 0.72);

    for (int i = 0; i < 4; ++i) {
        if (i >= lightCount) break;
        float3 L;
        float atten = 1.0;
        if (u.uLightPos[i].w > 0.5) {
            float3 toL = u.uLightPos[i].xyz - in.worldPos;
            float dist = length(toL);
            L = toL / max(dist, 1e-4);
            atten = 1.0 / (1.0 + 0.045 * dist + 0.0075 * dist * dist);
        } else {
            L = normalize(u.uLightPos[i].xyz);
        }
        float NdotL = max(dot(N, L), 0.0);
        float3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), shininess) * mix(0.35, 1.4, metallic + (1.0 - roughness) * 0.5);
        color += (diffScale * NdotL + specTint * spec) * u.uLightColor[i].rgb * atten;
    }

    float fres = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    color += mix(float3(0.18, 0.28, 0.45), base, 0.4) * fres * 0.55;
    color += u.uEmissive.rgb;
    color = color / (color + float3(0.85)) * 1.15;

    float a = u.uAlbedo.a * opacity;
    if (a <= 0.002) discard_fragment();
    return float4(clamp(color, 0.0, 1.0), a);
}
)MSL";

struct QuadUniformsCPU {
    float proj[16];
    float center[2];
    float size[2];
    float rotation;
    float radius;
    int   shape_kind;
    float grad_angle;
    float color1[4];
    float color2[4];
    float stroke_color[4];
    float stroke_width;
    float opacity;
    float _pad[2];
    float uv_rect[4];
};

struct TextUniformsCPU {
    float proj[16];
    float pivot[2];
    float rotation;
    float opacity;
    float color[4];
};

struct MeshUniformsCPU {
    float model[16];
    float view_proj[16];
    float cam_pos_ambient[4];
    float albedo[4];
    float mat_params[4];
    float emissive[4];
    float light_pos[4][4];
    float light_color[4][4];
};

int mtl_even(int v) {
    v = std::max(16, v);
    return (v % 2 == 0) ? v : (v + 1);
}

void mtl_ortho(float* m, int w, int h) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0]  =  2.0f / static_cast<float>(w);
    m[5]  = -2.0f / static_cast<float>(h);
    m[10] =  1.0f;
    m[12] = -1.0f;
    m[13] =  1.0f;
    m[15] =  1.0f;
}

m3d::Mat4 mtl_perspective(float fov_deg, float aspect, float zn, float zf) {
    float f = 1.0f / std::tan((fov_deg * kPi / 180.0f) * 0.5f);
    m3d::Mat4 r;
    r.m[0]  = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5]  = f;
    r.m[10] = zf / (zn - zf);
    r.m[11] = -1.0f;
    r.m[14] = (zn * zf) / (zn - zf);
    return r;
}

void mtl_anchor_center(Anchor anchor, float x, float y, float w, float h, float& cx, float& cy) {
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

struct MtlGlyph {
    float u0=0,v0=0,u1=0,v1=0,w=0,h=0,ox=0,oy=0,adv=0;
};

struct MtlFont {
    bool valid = false;
    float bake_size = 64.0f, scale = 1.0f, ascent = 0.0f;
    std::vector<unsigned char> ttf, pixels;
    stbtt_fontinfo info = {};
    int aw = 1024, ah = 1024, px = 2, py = 2, rh = 0;
    std::unordered_map<uint32_t, MtlGlyph> glyphs;
    id<MTLTexture> tex = nil;

    bool load(id<MTLDevice> dev, const std::string& path, float size = 64.0f) {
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
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                      width:aw height:ah mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        tex = [dev newTextureWithDescriptor:td];
        [tex replaceRegion:MTLRegionMake2D(0, 0, aw, ah) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:aw];
        return true;
    }

    const MtlGlyph& ensure(uint32_t cp) {
        auto it = glyphs.find(cp);
        if (it != glyphs.end()) return it->second;
        int gi = stbtt_FindGlyphIndex(&info, (int)cp), adv=0, lsb=0;
        stbtt_GetGlyphHMetrics(&info, gi, &adv, &lsb);
        int x0=0,y0=0,x1=0,y1=0;
        stbtt_GetGlyphBitmapBox(&info, gi, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        MtlGlyph g; g.adv = adv * scale; g.ox = (float)x0; g.oy = (float)y0; g.w = (float)gw; g.h = (float)gh;
        if (gw > 0 && gh > 0 && py + gh + 2 < ah) {
            if (px + gw + 2 >= aw) { px = 2; py += rh + 2; rh = 0; }
            stbtt_MakeGlyphBitmap(&info, pixels.data() + py * aw + px, gw, gh, aw, scale, scale, gi);
            g.u0=(float)px/aw; g.v0=(float)py/ah; g.u1=(float)(px+gw)/aw; g.v1=(float)(py+gh)/ah;
            px += gw + 2; rh = std::max(rh, gh);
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

struct MtlMesh {
    id<MTLBuffer> vb = nil;
    id<MTLBuffer> ib = nil;
    NSUInteger index_count = 0;
};

} // namespace

BuildStats run_render_metal(const Project& project, const BuildConfig& cfg) {
    BuildStats stats;
    stats.backend_requested = backend_to_string(cfg.backend);
    stats.backend_active = "metal";
    stats.backend_fallback = false;

    if (!FFmpegEncoder::is_ffmpeg_available()) {
        stats.error_message = "ffmpeg not found in PATH.";
        return stats;
    }

    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            stats.error_message = "MTLCreateSystemDefaultDevice returned nil (no Metal GPU available).";
            return stats;
        }
        stats.gl_renderer = std::string([[dev name] UTF8String]) + " (Apple Metal)";
        id<MTLCommandQueue> queue = [dev newCommandQueue];

        int base_w = (cfg.width_override > 0) ? cfg.width_override : project.width;
        int base_h = (cfg.height_override > 0) ? cfg.height_override : project.height;
        int out_w = mtl_even(static_cast<int>(std::round(base_w * cfg.scale)));
        int out_h = mtl_even(static_cast<int>(std::round(base_h * cfg.scale)));
        int fps = std::max(1, (cfg.fps_override > 0) ? cfg.fps_override : project.fps);
        int total_frames = std::max(1, static_cast<int>(std::round(project.duration * fps)));
        stats.width = out_w; stats.height = out_h; stats.fps = fps; stats.frames = total_frames;
        stats.output_path = cfg.output_path;

        // Compile MSL shaders
        NSError* err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:kMetalShaders options:nil error:&err];
        if (!lib) {
            stats.error_message = err ? std::string([[err localizedDescription] UTF8String]) : "Metal shader compile failed.";
            return stats;
        }

        // Vertex descriptors
        MTLVertexDescriptor* vd2d = [MTLVertexDescriptor vertexDescriptor];
        vd2d.attributes[0].format = MTLVertexFormatFloat2; vd2d.attributes[0].offset = 0; vd2d.attributes[0].bufferIndex = 0;
        vd2d.attributes[1].format = MTLVertexFormatFloat2; vd2d.attributes[1].offset = 8; vd2d.attributes[1].bufferIndex = 0;
        vd2d.layouts[0].stride = 16;

        MTLVertexDescriptor* vd3d = [MTLVertexDescriptor vertexDescriptor];
        vd3d.attributes[0].format = MTLVertexFormatFloat3; vd3d.attributes[0].offset = 0;  vd3d.attributes[0].bufferIndex = 0;
        vd3d.attributes[1].format = MTLVertexFormatFloat3; vd3d.attributes[1].offset = 12; vd3d.attributes[1].bufferIndex = 0;
        vd3d.attributes[2].format = MTLVertexFormatFloat2; vd3d.attributes[2].offset = 24; vd3d.attributes[2].bufferIndex = 0;
        vd3d.layouts[0].stride = sizeof(Vertex3D);

        auto make_pso = [&](NSString* vsName, NSString* fsName, MTLVertexDescriptor* vd, bool depth) -> id<MTLRenderPipelineState> {
            MTLRenderPipelineDescriptor* pd = [[MTLRenderPipelineDescriptor alloc] init];
            pd.vertexFunction = [lib newFunctionWithName:vsName];
            pd.fragmentFunction = [lib newFunctionWithName:fsName];
            pd.vertexDescriptor = vd;
            pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            pd.colorAttachments[0].blendingEnabled = YES;
            pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
            pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            if (depth) pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            else pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            NSError* perr = nil;
            return [dev newRenderPipelineStateWithDescriptor:pd error:&perr];
        };

        id<MTLRenderPipelineState> pso_shape = make_pso(@"quad_vs", @"shape_fs", vd2d, false);
        id<MTLRenderPipelineState> pso_text  = make_pso(@"text_vs", @"text_fs",  vd2d, false);
        id<MTLRenderPipelineState> pso_3d    = make_pso(@"mesh3d_vs", @"mesh3d_fs", vd3d, true);

        MTLDepthStencilDescriptor* dsd_on = [[MTLDepthStencilDescriptor alloc] init];
        dsd_on.depthCompareFunction = MTLCompareFunctionLess; dsd_on.depthWriteEnabled = YES;
        MTLDepthStencilDescriptor* dsd_off = [[MTLDepthStencilDescriptor alloc] init];
        dsd_off.depthCompareFunction = MTLCompareFunctionAlways; dsd_off.depthWriteEnabled = NO;
        id<MTLDepthStencilState> ds_on = [dev newDepthStencilStateWithDescriptor:dsd_on];
        id<MTLDepthStencilState> ds_off = [dev newDepthStencilStateWithDescriptor:dsd_off];

        MTLSamplerDescriptor* sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = MTLSamplerMinMagFilterLinear; sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.sAddressMode = MTLSamplerAddressModeClampToEdge; sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        id<MTLSamplerState> sampler = [dev newSamplerStateWithDescriptor:sd];

        // Offscreen color & depth textures
        MTLTextureDescriptor* ct_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                           width:out_w height:out_h mipmapped:NO];
        ct_desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        ct_desc.storageMode = MTLStorageModeManaged;
        id<MTLTexture> color_tex = [dev newTextureWithDescriptor:ct_desc];

        MTLTextureDescriptor* dt_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                           width:out_w height:out_h mipmapped:NO];
        dt_desc.usage = MTLTextureUsageRenderTarget;
        dt_desc.storageMode = MTLStorageModePrivate;
        id<MTLTexture> depth_tex = [dev newTextureWithDescriptor:dt_desc];

        const float qv[] = {-0.5f,-0.5f,0,0, 0.5f,-0.5f,1,0, 0.5f,0.5f,1,1, -0.5f,-0.5f,0,0, 0.5f,0.5f,1,1, -0.5f,0.5f,0,1};
        id<MTLBuffer> quad_vb = [dev newBufferWithBytes:qv length:sizeof(qv) options:MTLResourceStorageModeShared];

        Project rp = project;
        if (out_w != project.width || out_h != project.height) {
            float sx = (float)out_w / project.width, sy = (float)out_h / project.height, s = std::min(sx, sy);
            rp.width = out_w; rp.height = out_h;
            for (auto& e : rp.elements) {
                if (is_3d_type(e.type)) continue;
                e.x *= sx; e.y *= sy; e.x2 *= sx; e.y2 *= sy; e.w *= sx; e.h *= sy;
                e.r *= s; e.radius *= s; e.stroke_width *= s; e.font_size *= s; e.max_width *= sx;
                for (auto& kf : e.keyframes) {
                    if (kf.x) *kf.x *= sx;
                    if (kf.y) *kf.y *= sy;
                    if (kf.x2) *kf.x2 *= sx;
                    if (kf.y2) *kf.y2 *= sy;
                    if (kf.w) *kf.w *= sx;
                    if (kf.h) *kf.h *= sy;
                    if (kf.r) *kf.r *= s;
                    if (kf.radius) *kf.radius *= s;
                    if (kf.stroke_width) *kf.stroke_width *= s;
                    if (kf.font_size) *kf.font_size *= s;
                }
            }
        }

        std::unordered_map<std::string, MtlMesh> mesh_cache;
        std::unordered_map<std::string, MtlFont> font_cache;
        std::string sys_font = FontAtlas::find_system_font();

        auto get_mesh = [&](const Element& elem) -> MtlMesh* {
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
            MtlMesh mm;
            if (!md.vertices.empty() && !md.indices.empty()) {
                mm.vb = [dev newBufferWithBytes:md.vertices.data() length:md.vertices.size()*sizeof(Vertex3D) options:MTLResourceStorageModeShared];
                mm.ib = [dev newBufferWithBytes:md.indices.data() length:md.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
                mm.index_count = md.indices.size();
            }
            return &mesh_cache.emplace(key, std::move(mm)).first->second;
        };

        for (const auto& e : rp.elements) {
            if (is_3d_type(e.type)) get_mesh(e);
            else if (e.type == ElementType::Text) {
                std::string fp = e.font.empty() ? (rp.default_font.empty() ? sys_font : resolve_asset_path(rp.base_dir, rp.default_font))
                                                : resolve_asset_path(rp.base_dir, e.font);
                if (font_cache.find(fp) == font_cache.end()) {
                    MtlFont f; f.load(dev, fp, 64.0f);
                    font_cache.emplace(fp, std::move(f));
                }
            }
        }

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

        float ortho[16]; mtl_ortho(ortho, out_w, out_h);
        size_t row_bytes = static_cast<size_t>(out_w) * 4;
        std::vector<unsigned char> frame_buf(row_bytes * out_h);
        auto t0 = std::chrono::steady_clock::now();
        bool write_ok = true;

        for (int frame = 0; frame < total_frames; ++frame) {
            double time_sec = static_cast<double>(frame) / static_cast<double>(fps);
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
            rpd.colorAttachments[0].texture = color_tex;
            rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
            rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
            rpd.colorAttachments[0].clearColor = MTLClearColorMake(rp.background.r, rp.background.g, rp.background.b, rp.background.a);
            rpd.depthAttachment.texture = depth_tex;
            rpd.depthAttachment.loadAction = MTLLoadActionClear;
            rpd.depthAttachment.storeAction = MTLStoreActionDontCare;
            rpd.depthAttachment.clearDepth = 1.0;

            id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];

            auto draw_quad = [&](float cx, float cy, float w, float h, float rot_deg, float radius, int kind,
                                 const Color& c1, const Color& c2, float grad_deg, float sw, const Color& sc, float opacity) {
                QuadUniformsCPU u = {};
                std::memcpy(u.proj, ortho, sizeof(ortho));
                u.center[0]=cx; u.center[1]=cy; u.size[0]=w+2.0f; u.size[1]=h+2.0f;
                u.rotation = rot_deg * kPi / 180.0f; u.radius = radius; u.shape_kind = kind;
                u.grad_angle = grad_deg * kPi / 180.0f;
                u.color1[0]=c1.r; u.color1[1]=c1.g; u.color1[2]=c1.b; u.color1[3]=c1.a;
                u.color2[0]=c2.r; u.color2[1]=c2.g; u.color2[2]=c2.b; u.color2[3]=c2.a;
                u.stroke_color[0]=sc.r; u.stroke_color[1]=sc.g; u.stroke_color[2]=sc.b; u.stroke_color[3]=sc.a;
                u.stroke_width = sw; u.opacity = opacity;
                [enc setRenderPipelineState:pso_shape];
                [enc setDepthStencilState:ds_off];
                [enc setVertexBuffer:quad_vb offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            };

            if (rp.background2.has_value()) {
                draw_quad(out_w*0.5f, out_h*0.5f, (float)out_w, (float)out_h, 0, 0, 0,
                          rp.background, *rp.background2, rp.background_angle, 0, rp.background, 1.0f);
            }

            // Pass 1: 3D
            EvaluatedCamera cam = evaluate_camera(rp.camera, time_sec);
            float aspect = (float)out_w / std::max(1.0f, (float)out_h);
            m3d::Mat4 vp3d = m3d::Mat4::multiply(mtl_perspective(cam.fov, aspect, cam.near_plane, cam.far_plane),
                                                 m3d::Mat4::look_at(cam.pos, cam.target, cam.up));
            [enc setRenderPipelineState:pso_3d];
            [enc setDepthStencilState:ds_on];
            for (const auto& elem : rp.elements) {
                if (!is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
                EvaluatedElement ev = evaluate_element(elem, time_sec);
                if (ev.opacity <= 0.001f) continue;
                MtlMesh* m = get_mesh(elem);
                if (!m || m->index_count == 0) continue;
                m3d::Mat4 model = m3d::Mat4::trs(ev.pos, ev.rot, ev.scale3);
                MeshUniformsCPU u = {};
                std::memcpy(u.model, model.m, sizeof(model.m));
                std::memcpy(u.view_proj, vp3d.m, sizeof(vp3d.m));
                u.cam_pos_ambient[0]=cam.pos.x; u.cam_pos_ambient[1]=cam.pos.y; u.cam_pos_ambient[2]=cam.pos.z; u.cam_pos_ambient[3]=rp.ambient;
                u.albedo[0]=ev.color.r; u.albedo[1]=ev.color.g; u.albedo[2]=ev.color.b; u.albedo[3]=ev.color.a;
                int lc = std::min(4, (int)rp.lights.size());
                u.mat_params[0]=ev.metallic; u.mat_params[1]=ev.roughness; u.mat_params[2]=ev.opacity; u.mat_params[3]=(float)lc;
                Color em = elem.emissive.value_or(Color{0,0,0,1});
                float es = elem.emissive.has_value() ? ev.emissive_strength : 0.0f;
                u.emissive[0]=em.r*es; u.emissive[1]=em.g*es; u.emissive[2]=em.b*es;
                for (int li = 0; li < lc; ++li) {
                    const auto& l = rp.lights[li];
                    u.light_pos[li][0]=l.pos.x; u.light_pos[li][1]=l.pos.y; u.light_pos[li][2]=l.pos.z; u.light_pos[li][3]=l.is_point ? 1.0f : 0.0f;
                    u.light_color[li][0]=l.color.r*l.intensity; u.light_color[li][1]=l.color.g*l.intensity; u.light_color[li][2]=l.color.b*l.intensity;
                }
                [enc setTriangleFillMode:elem.wireframe ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
                [enc setVertexBuffer:m->vb offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:m->index_count indexType:MTLIndexTypeUInt32 indexBuffer:m->ib indexBufferOffset:0];
            }
            [enc setTriangleFillMode:MTLTriangleFillModeFill];

            // Pass 2: 2D overlays
            for (const auto& elem : rp.elements) {
                if (is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
                EvaluatedElement ev = evaluate_element(elem, time_sec);
                if (ev.opacity <= 0.001f) continue;
                if (elem.type == ElementType::Rect || elem.type == ElementType::RoundedRect) {
                    float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                    mtl_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                    draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                              ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                              ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity);
                } else if (elem.type == ElementType::Circle) {
                    float d = ev.r * 2.0f * ev.scale, cx=0, cy=0;
                    mtl_anchor_center(elem.anchor, ev.x, ev.y, d, d, cx, cy);
                    draw_quad(cx, cy, d, d, ev.rotation, 0.0f, 1,
                              ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                              ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity);
                } else if (elem.type == ElementType::Line) {
                    float dx = ev.x2 - ev.x, dy = ev.y2 - ev.y, len = std::sqrt(dx*dx+dy*dy);
                    if (len >= 0.1f) {
                        float t = std::max(1.0f, ev.stroke_width > 0 ? ev.stroke_width : 4.0f) * ev.scale;
                        draw_quad((ev.x+ev.x2)*0.5f, (ev.y+ev.y2)*0.5f, len, t, std::atan2(dy,dx)*180.0f/kPi, t*0.5f, 0,
                                  ev.color, ev.color, 0, 0, ev.color, ev.opacity);
                    }
                } else if (elem.type == ElementType::Text && !elem.text.empty()) {
                    std::string fp = elem.font.empty() ? (rp.default_font.empty() ? sys_font : resolve_asset_path(rp.base_dir, rp.default_font))
                                                       : resolve_asset_path(rp.base_dir, elem.font);
                    auto it = font_cache.find(fp);
                    if (it == font_cache.end() || !it->second.valid) continue;
                    auto& f = it->second;
                    float fsize = ev.font_size * ev.scale, s = fsize / f.bake_size, lstep = fsize * elem.line_height;
                    auto lines = f.wrap_text(elem.text, fsize, elem.max_width > 0 ? elem.max_width * ev.scale : 0.0f);
                    float max_lw = 0; std::vector<float> lws;
                    for (auto& ln : lines) { float lw = f.measure_line(ln, fsize); lws.push_back(lw); max_lw = std::max(max_lw, lw); }
                    float total_h = lines.size() * lstep;
                    float sx = ev.x, sy = ev.y;
                    if (elem.anchor == Anchor::TopCenter || elem.anchor == Anchor::Center || elem.anchor == Anchor::BottomCenter) sx -= max_lw * 0.5f;
                    else if (elem.anchor == Anchor::TopRight || elem.anchor == Anchor::CenterRight || elem.anchor == Anchor::BottomRight) sx -= max_lw;
                    if (elem.anchor == Anchor::CenterLeft || elem.anchor == Anchor::Center || elem.anchor == Anchor::CenterRight) sy -= total_h * 0.5f;
                    else if (elem.anchor == Anchor::BottomLeft || elem.anchor == Anchor::BottomCenter || elem.anchor == Anchor::BottomRight) sy -= total_h;
                    std::vector<float> verts;
                    float by = sy + f.ascent * s;
                    for (size_t li = 0; li < lines.size(); ++li) {
                        float px = sx;
                        if (elem.align == Align::Center) px += (max_lw - lws[li]) * 0.5f;
                        else if (elem.align == Align::Right) px += (max_lw - lws[li]);
                        size_t i = 0;
                        while (i < lines[li].size()) {
                            const auto& g = f.ensure(FontAtlas::next_utf8(lines[li], i));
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
                    TextUniformsCPU u = {};
                    std::memcpy(u.proj, ortho, sizeof(ortho));
                    u.pivot[0]=sx+max_lw*0.5f; u.pivot[1]=sy+total_h*0.5f;
                    u.rotation = ev.rotation * kPi / 180.0f; u.opacity = ev.opacity;
                    u.color[0]=ev.color.r; u.color[1]=ev.color.g; u.color[2]=ev.color.b; u.color[3]=ev.color.a;
                    id<MTLBuffer> tvb = [dev newBufferWithBytes:verts.data() length:verts.size()*sizeof(float) options:MTLResourceStorageModeShared];
                    [enc setRenderPipelineState:pso_text];
                    [enc setDepthStencilState:ds_off];
                    [enc setVertexBuffer:tvb offset:0 atIndex:0];
                    [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                    [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                    [enc setFragmentTexture:f.tex atIndex:0];
                    [enc setFragmentSamplerState:sampler atIndex:0];
                    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:verts.size()/4];
                }
            }

            [enc endEncoding];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit synchronizeResource:color_tex];
            [blit endEncoding];
            [cb commit];
            [cb waitUntilCompleted];

            [color_tex getBytes:frame_buf.data() bytesPerRow:row_bytes fromRegion:MTLRegionMake2D(0, 0, out_w, out_h) mipmapLevel:0];
            if (!encoder.write_frame(frame_buf.data(), frame_buf.size())) { write_ok = false; break; }
            if (!cfg.json_output && (frame % std::max(1, fps / 2) == 0 || frame + 1 == total_frames)) {
                int pct = static_cast<int>(std::round(100.0 * (frame + 1) / total_frames));
                std::cerr << "\r[vcli metal] Rendering " << (frame + 1) << "/" << total_frames << " (" << pct << "%)" << std::flush;
            }
        }

        bool close_ok = encoder.close();
        auto t1 = std::chrono::steady_clock::now();
        stats.elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
        stats.render_fps = (stats.elapsed_sec > 1e-6) ? (total_frames / stats.elapsed_sec) : 0.0;
        if (!cfg.json_output) std::cerr << "\n";
        if (!write_ok || !close_ok) {
            stats.error_message = "FFmpeg encoding failed during Metal render.";
            return stats;
        }
        stats.ok = true;
        return stats;
    }
}

} // namespace lv

#endif // __APPLE__ && LV_ENABLE_METAL
