#include "backend.hpp"

#include <algorithm>
#include <cctype>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  static bool can_load_lib(const char* name) {
      HMODULE m = LoadLibraryA(name);
      if (m) { FreeLibrary(m); return true; }
      return false;
  }
#elif defined(__linux__)
  #include <dlfcn.h>
  static bool can_load_lib(const char* name) {
      void* h = dlopen(name, RTLD_LAZY | RTLD_LOCAL);
      if (h) { dlclose(h); return true; }
      return false;
  }
#else
  #include <dlfcn.h>
  static bool can_load_lib(const char* name) {
      void* h = dlopen(name, RTLD_LAZY | RTLD_LOCAL);
      if (h) { dlclose(h); return true; }
      return false;
  }
#endif

namespace lv {

std::vector<BackendInfo> detect_backends() {
    std::vector<BackendInfo> list;

    list.push_back({"opengl", "OpenGL 3.3 Core", true, true});

#if defined(_WIN32)
    bool has_vk   = can_load_lib("vulkan-1.dll");
    bool has_dx11 = can_load_lib("d3d11.dll");
    bool has_dx12 = can_load_lib("d3d12.dll");
#if defined(LV_ENABLE_VULKAN)
    list.push_back({"vulkan", "Vulkan",      has_vk,   has_vk});
#else
    list.push_back({"vulkan", "Vulkan",      has_vk,   false});
#endif
    list.push_back({"dx11",   "Direct3D 11", has_dx11, has_dx11});
    list.push_back({"dx12",   "Direct3D 12", has_dx12, has_dx12});
#elif defined(__APPLE__)
    bool has_vk = can_load_lib("libvulkan.1.dylib") || can_load_lib("/usr/local/lib/libMoltenVK.dylib");
#if defined(LV_ENABLE_METAL)
    list.push_back({"metal",  "Apple Metal",       true,   true});
#else
    list.push_back({"metal",  "Apple Metal",       false,  false});
#endif
#if defined(LV_ENABLE_VULKAN)
    list.push_back({"vulkan", "Vulkan (MoltenVK)", has_vk, has_vk});
#else
    list.push_back({"vulkan", "Vulkan (MoltenVK)", has_vk, false});
#endif
    list.push_back({"dx11",   "Direct3D 11",       false,  false});
    list.push_back({"dx12",   "Direct3D 12",       false,  false});
#else
    bool has_vk = can_load_lib("libvulkan.so.1") || can_load_lib("libvulkan.so");
    list.push_back({"metal",  "Apple Metal", false,  false});
#if defined(LV_ENABLE_VULKAN)
    list.push_back({"vulkan", "Vulkan",      has_vk, has_vk});
#else
    list.push_back({"vulkan", "Vulkan",      has_vk, false});
#endif
    list.push_back({"dx11",   "Direct3D 11", false,  false});
    list.push_back({"dx12",   "Direct3D 12", false,  false});
#endif

    return list;
}

bool parse_backend(const std::string& raw, RenderBackend& out) {
    std::string k = raw;
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (k == "auto" || k == "default") { out = RenderBackend::Auto;   return true; }
    if (k == "opengl" || k == "gl")    { out = RenderBackend::OpenGL; return true; }
    if (k == "vulkan" || k == "vk")    { out = RenderBackend::Vulkan; return true; }
    if (k == "dx11" || k == "d3d11")   { out = RenderBackend::DX11;   return true; }
    if (k == "dx12" || k == "d3d12")   { out = RenderBackend::DX12;   return true; }
    if (k == "metal" || k == "mtl")    { out = RenderBackend::Metal;  return true; }
    return false;
}

std::string backend_to_string(RenderBackend b) {
    switch (b) {
        case RenderBackend::Auto:   return "auto";
        case RenderBackend::OpenGL: return "opengl";
        case RenderBackend::Vulkan: return "vulkan";
        case RenderBackend::DX11:   return "dx11";
        case RenderBackend::DX12:   return "dx12";
        case RenderBackend::Metal:  return "metal";
    }
    return "opengl";
}

BackendSelection resolve_backend(RenderBackend requested) {
    BackendSelection sel;
    sel.requested = requested;
    sel.active = RenderBackend::OpenGL;
    sel.used_fallback = false;

    if (requested == RenderBackend::Auto || requested == RenderBackend::OpenGL) {
        return sel;
    }

    auto infos = detect_backends();
    std::string req_id = backend_to_string(requested);
    bool detected = false;
    bool native = false;
    std::string disp = req_id;
    for (const auto& info : infos) {
        if (info.id == req_id) {
            detected = info.api_detected;
            native = info.native_implemented;
            disp = info.name;
            break;
        }
    }

    if (native) {
        sel.active = requested;
        sel.used_fallback = false;
        return sel;
    }

    sel.used_fallback = true;
    if (detected) {
        sel.note = disp + " runtime detected, native " + disp +
                   " SDK headers not linked in this build — using OpenGL 3.3 Core backend.";
    } else {
        sel.note = disp + " runtime not available on this system — using OpenGL 3.3 Core backend.";
    }
    return sel;
}

} // namespace lv
