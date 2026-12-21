#pragma once

namespace lv::hlsl {

// Shared HLSL 5.0 shaders for both Direct3D 11 and Direct3D 12 backends!

inline constexpr const char* kQuadVS = R"HLSL(
cbuffer QuadCB : register(b0) {
    float4x4 uProj;
    float2 uCenter;
    float2 uSize;
    float  uRotation;
    float  uRadius;
    int    uShapeKind;
    float  uGradAngle;
    float4 uColor1;
    float4 uColor2;
    float4 uStrokeColor;
    float  uStrokeWidth;
    float  uOpacity;
    float2 _pad0;
    float4 uUVRect;
};

struct VSIn {
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
};

struct VSOut {
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float2 local : TEXCOORD1;
};

VSOut main(VSIn i) {
    float2 scaled = i.pos * uSize;
    float c = cos(uRotation);
    float s = sin(uRotation);
    float2 rot = float2(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
    float2 world = uCenter + rot;
    VSOut o;
    o.pos = mul(uProj, float4(world, 0.0, 1.0));
    o.uv = i.uv;
    o.local = scaled;
    return o;
}
)HLSL";

inline constexpr const char* kShapePS = R"HLSL(
cbuffer QuadCB : register(b0) {
    float4x4 uProj;
    float2 uCenter;
    float2 uSize;
    float  uRotation;
    float  uRadius;
    int    uShapeKind;
    float  uGradAngle;
    float4 uColor1;
    float4 uColor2;
    float4 uStrokeColor;
    float  uStrokeWidth;
    float  uOpacity;
    float2 _pad0;
    float4 uUVRect;
};

struct PSIn {
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float2 local : TEXCOORD1;
};

float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdEllipseSimple(float2 p, float2 r) {
    float k0 = length(p / r);
    float k1 = length(p / (r * r));
    return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

float4 main(PSIn i) : SV_TARGET {
    float2 halfSize = uSize * 0.5;
    float d;
    if (uShapeKind == 1) {
        d = sdEllipseSimple(i.local, max(halfSize - 0.5, float2(0.5, 0.5)));
    } else {
        float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
        d = sdRoundedBox(i.local, halfSize - 0.5, r);
    }

    float aa = max(fwidth(d), 0.75);
    float outerAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);

    float2 dir = float2(cos(uGradAngle), sin(uGradAngle));
    float t = clamp(dot(i.uv - 0.5, dir) + 0.5, 0.0, 1.0);
    float4 fillCol = lerp(uColor1, uColor2, t);

    float4 col = fillCol;
    if (uStrokeWidth > 0.0) {
        float innerEdge = -uStrokeWidth;
        float strokeMix = smoothstep(innerEdge - aa * 0.5, innerEdge + aa * 0.5, d);
        col = lerp(fillCol, uStrokeColor, strokeMix);
    }

    float finalA = col.a * outerAlpha * uOpacity;
    if (finalA <= 0.001) discard;
    return float4(col.rgb, finalA);
}
)HLSL";

inline constexpr const char* kTextVS = R"HLSL(
cbuffer TextCB : register(b0) {
    float4x4 uProj;
    float2 uPivot;
    float  uRotation;
    float  uOpacity;
    float4 uColor;
};

struct VSIn {
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
};

struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut main(VSIn i) {
    float2 d = i.pos - uPivot;
    float c = cos(uRotation);
    float s = sin(uRotation);
    float2 r = float2(d.x * c - d.y * s, d.x * s + d.y * c) + uPivot;
    VSOut o;
    o.pos = mul(uProj, float4(r, 0.0, 1.0));
    o.uv = i.uv;
    return o;
}
)HLSL";

inline constexpr const char* kTextPS = R"HLSL(
cbuffer TextCB : register(b0) {
    float4x4 uProj;
    float2 uPivot;
    float  uRotation;
    float  uOpacity;
    float4 uColor;
};

Texture2D    uAtlas   : register(t0);
SamplerState uSampler : register(s0);

struct PSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn i) : SV_TARGET {
    float alpha = uAtlas.Sample(uSampler, i.uv).r;
    float a = alpha * uColor.a * uOpacity;
    if (a <= 0.002) discard;
    return float4(uColor.rgb, a);
}
)HLSL";

inline constexpr const char* kImagePS = R"HLSL(
cbuffer QuadCB : register(b0) {
    float4x4 uProj;
    float2 uCenter;
    float2 uSize;
    float  uRotation;
    float  uRadius;
    int    uShapeKind;
    float  uGradAngle;
    float4 uColor1;
    float4 uColor2;
    float4 uStrokeColor;
    float  uStrokeWidth;
    float  uOpacity;
    float2 _pad0;
    float4 uUVRect;
};

Texture2D    uTex     : register(t0);
SamplerState uSampler : register(s0);

struct PSIn {
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float2 local : TEXCOORD1;
};

float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float4 main(PSIn i) : SV_TARGET {
    float2 uv = lerp(uUVRect.xy, uUVRect.zw, i.uv);
    float4 texCol = uTex.Sample(uSampler, uv);
    float mask = 1.0;
    if (uRadius > 0.0) {
        float2 halfSize = uSize * 0.5;
        float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
        float d = sdRoundedBox(i.local, halfSize - 0.5, r);
        float aa = max(fwidth(d), 0.75);
        mask = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
    }
    float a = texCol.a * mask * uOpacity;
    if (a <= 0.001) discard;
    return float4(texCol.rgb, a);
}
)HLSL";

inline constexpr const char* kMesh3DVS = R"HLSL(
cbuffer MeshCB : register(b0) {
    float4x4 uModel;
    float4x4 uViewProj;
    float4 uCamPosAndAmbient;  // xyz = camPos, w = ambient
    float4 uAlbedo;
    float4 uMatParams;         // x = metallic, y = roughness, z = opacity, w = lightCount
    float4 uEmissive;          // xyz = emissive RGB
    float4 uLightPos[4];       // xyz = pos/dir, w = isPoint (0/1)
    float4 uLightColor[4];     // xyz = rgb * intensity
};

struct VSIn {
    float3 pos  : POSITION;
    float3 norm : NORMAL;
    float2 uv   : TEXCOORD0;
};

struct VSOut {
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
};

VSOut main(VSIn i) {
    float4 wp = mul(uModel, float4(i.pos, 1.0));
    VSOut o;
    o.worldPos = wp.xyz;
    o.normal = mul((float3x3)uModel, i.norm);
    o.uv = i.uv;
    o.pos = mul(uViewProj, wp);
    return o;
}
)HLSL";

inline constexpr const char* kMesh3DPS = R"HLSL(
cbuffer MeshCB : register(b0) {
    float4x4 uModel;
    float4x4 uViewProj;
    float4 uCamPosAndAmbient;
    float4 uAlbedo;
    float4 uMatParams;
    float4 uEmissive;
    float4 uLightPos[4];
    float4 uLightColor[4];
};

struct PSIn {
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
    bool   isFront  : SV_IsFrontFace;
};

float4 main(PSIn i) : SV_TARGET {
    float3 N = normalize(i.normal);
    if (!i.isFront) N = -N;
    float3 V = normalize(uCamPosAndAmbient.xyz - i.worldPos);

    float3 base = uAlbedo.rgb;
    float ambient = uCamPosAndAmbient.w;
    float metallic = uMatParams.x;
    float roughness = uMatParams.y;
    float opacity = uMatParams.z;
    int lightCount = (int)uMatParams.w;

    float3 color = base * ambient;
    float shininess = lerp(180.0, 6.0, roughness * roughness);
    float3 specTint = lerp(float3(0.06, 0.06, 0.06), base, metallic);
    float3 diffScale = base * (1.0 - metallic * 0.72);

    [unroll]
    for (int li = 0; li < 4; ++li) {
        if (li >= lightCount) break;
        float3 L;
        float atten = 1.0;
        if (uLightPos[li].w > 0.5) {
            float3 toL = uLightPos[li].xyz - i.worldPos;
            float dist = length(toL);
            L = toL / max(dist, 1e-4);
            // Smooth long-range falloff so headlights & street lamps spread broadly across the road
            atten = 1.0 / (1.0 + 0.022 * dist + 0.0022 * dist * dist);
        } else {
            L = normalize(uLightPos[li].xyz);
        }
        float NdotL = max(dot(N, L), 0.0);
        float wrapDiff = (dot(N, L) + 0.35) / 1.35;
        wrapDiff = max(wrapDiff, 0.0);
        float diff = lerp(NdotL, wrapDiff, 0.35);
        float3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), shininess) * lerp(0.55, 1.85, metallic + (1.0 - roughness) * 0.55);
        color += (diffScale * diff + specTint * spec) * uLightColor[li].rgb * atten;
    }

    float fres = pow(1.0 - max(dot(N, V), 0.0), 2.8);
    color += lerp(float3(0.22, 0.30, 0.48), base, 0.42) * fres * 0.62;
    color += uEmissive.rgb;

    color = color / (color + float3(0.78, 0.78, 0.78)) * 1.18;
    float edgeFade = 1.0;
    if (opacity < 0.85) {
        // Soft radial volumetric falloff for transparent glow halos / light cones (zero hard edges!)
        edgeFade = pow(saturate(abs(dot(N, V))), 2.2);
    }
    float a = uAlbedo.a * opacity * edgeFade;
    if (a <= 0.002) discard;
    return float4(clamp(color, 0.0, 1.0), a);
}
)HLSL";

// Shared C++ constant buffer structs (must match HLSL packing!)
struct alignas(16) QuadCB {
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

struct alignas(16) TextCB {
    float proj[16];
    float pivot[2];
    float rotation;
    float opacity;
    float color[4];
};

struct alignas(16) MeshCB {
    float model[16];
    float view_proj[16];
    float cam_pos_ambient[4];
    float albedo[4];
    float mat_params[4];
    float emissive[4];
    float light_pos[4][4];
    float light_color[4][4];
};

} // namespace lv::hlsl
