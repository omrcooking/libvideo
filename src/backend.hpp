#pragma once

#include <string>
#include <vector>

namespace lv {

enum class RenderBackend {
    Auto,
    OpenGL,
    Vulkan,
    DX11,
    DX12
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

struct OptionalModules {
    bool dlss_dll_found = false;
    bool rt_dll_found = false;
    std::string dlss_path;
    std::string rt_path;
};

std::vector<BackendInfo> detect_backends();
OptionalModules detect_nvidia_modules();
bool parse_backend(const std::string& raw, RenderBackend& out);
std::string backend_to_string(RenderBackend b);
BackendSelection resolve_backend(RenderBackend requested);

} // namespace lv
