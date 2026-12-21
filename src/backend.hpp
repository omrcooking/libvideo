#pragma once

#include <string>
#include <vector>

namespace lv {

enum class RenderBackend {
    Auto,
    OpenGL,
    Vulkan,
    DX11,
    DX12,
    Metal
};

struct BackendInfo {
    std::string id;        // "opengl", "vulkan", "dx11", "dx12"
    std::string name;      // Display name
    bool api_detected = false;
    bool native_implemented = false;
};

struct BackendSelection {
    RenderBackend requested = RenderBackend::Auto;
    RenderBackend active = RenderBackend::OpenGL;
    bool used_fallback = false;
    std::string note;
};

struct HardwareRTInfo {
    bool vulkan_rt_ready = false;
    std::string device_name;
};

std::vector<BackendInfo> detect_backends();
bool parse_backend(const std::string& raw, RenderBackend& out);
std::string backend_to_string(RenderBackend b);
BackendSelection resolve_backend(RenderBackend requested);

} // namespace lv
