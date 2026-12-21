#if defined(LV_ENABLE_VULKAN)

#include "renderer_vk.hpp"

#include "encoder.hpp"
#include "font_atlas.hpp"
#include "math3d.hpp"
#include "mesh3d.hpp"
#include "scene.hpp"
#include "vk_shaders.hpp"

#include "../third_party/stb_truetype.h"

#include <vulkan/vulkan.h>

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

int vk_even(int v) {
    v = std::max(16, v);
    return (v % 2 == 0) ? v : (v + 1);
}

void vk_anchor_center(Anchor anchor, float x, float y, float w, float h, float& cx, float& cy) {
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

void vk_build_ortho(float* m, int w, int h) {
    // Vulkan NDC: top-left (-1,-1), bottom-right (+1,+1), depth [0,1]
    std::memset(m, 0, 16 * sizeof(float));
    m[0]  =  2.0f / static_cast<float>(w);
    m[5]  =  2.0f / static_cast<float>(h);
    m[10] =  1.0f;
    m[12] = -1.0f;
    m[13] = -1.0f;
    m[15] =  1.0f;
}

m3d::Mat4 vk_perspective(float fov_deg, float aspect, float zn, float zf) {
    // Vulkan clip-space has Y pointing DOWN and depth [0, 1]
    float f = 1.0f / std::tan((fov_deg * kPi / 180.0f) * 0.5f);
    m3d::Mat4 r;
    r.m[0]  = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5]  = -f;
    r.m[10] = zf / (zn - zf);
    r.m[11] = -1.0f;
    r.m[14] = (zn * zf) / (zn - zf);
    return r;
}

struct QuadPC {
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

struct TextPC {
    float proj[16];
    float pivot[2];
    float rotation;
    float opacity;
    float color[4];
};

struct MeshUBO {
    float model[16];
    float view_proj[16];
    float cam_pos_ambient[4];
    float albedo[4];
    float mat_params[4];
    float emissive[4];
    float light_pos[4][4];
    float light_color[4][4];
};

struct VkGlyph {
    float u0=0,v0=0,u1=0,v1=0,w=0,h=0,ox=0,oy=0,adv=0;
};

struct VkFont {
    bool valid = false;
    float bake_size = 64.0f, scale = 1.0f, ascent = 0.0f;
    std::vector<unsigned char> ttf, pixels;
    stbtt_fontinfo info = {};
    int aw = 1024, ah = 1024, px = 2, py = 2, rh = 0;
    std::unordered_map<uint32_t, VkGlyph> glyphs;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet dset = VK_NULL_HANDLE;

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

    const VkGlyph& ensure(uint32_t cp) {
        auto it = glyphs.find(cp);
        if (it != glyphs.end()) return it->second;
        int gi = stbtt_FindGlyphIndex(&info, (int)cp), adv=0, lsb=0;
        stbtt_GetGlyphHMetrics(&info, gi, &adv, &lsb);
        int x0=0,y0=0,x1=0,y1=0;
        stbtt_GetGlyphBitmapBox(&info, gi, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        VkGlyph g; g.adv = adv * scale; g.ox = (float)x0; g.oy = (float)y0; g.w = (float)gw; g.h = (float)gh;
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

uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties& mp, uint32_t filter, VkMemoryPropertyFlags props) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((filter & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
    }
    return 0;
}

VkShaderModule make_shader_mod(VkDevice dev, const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = bytes;
    ci.pCode = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    vkCreateShaderModule(dev, &ci, nullptr, &mod);
    return mod;
}

struct VkBuf {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

struct VkMesh {
    VkBuf vb, ib;
    uint32_t index_count = 0;
};

} // namespace

BuildStats run_render_vulkan(const Project& project, const BuildConfig& cfg) {
    BuildStats stats;
    stats.backend_requested = backend_to_string(cfg.backend);
    stats.backend_active = "vulkan";
    stats.backend_fallback = false;

    if (!FFmpegEncoder::is_ffmpeg_available()) {
        stats.error_message = "ffmpeg not found in PATH.";
        return stats;
    }

    int base_w = (cfg.width_override > 0) ? cfg.width_override : project.width;
    int base_h = (cfg.height_override > 0) ? cfg.height_override : project.height;
    int out_w = vk_even(static_cast<int>(std::round(base_w * cfg.scale)));
    int out_h = vk_even(static_cast<int>(std::round(base_h * cfg.scale)));
    int fps = std::max(1, (cfg.fps_override > 0) ? cfg.fps_override : project.fps);
    int total_frames = std::max(1, static_cast<int>(std::round(project.duration * fps)));
    stats.width = out_w; stats.height = out_h; stats.fps = fps; stats.frames = total_frames;
    stats.output_path = cfg.output_path;

    // 1. Instance
    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "vcli";
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ici = {};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;
    VkInstance inst = VK_NULL_HANDLE;
    if (vkCreateInstance(&ici, nullptr, &inst) != VK_SUCCESS) {
        stats.error_message = "vkCreateInstance failed.";
        return stats;
    }

    // 2. Physical device (prefer discrete GPU)
    uint32_t pd_count = 0;
    vkEnumeratePhysicalDevices(inst, &pd_count, nullptr);
    if (pd_count == 0) {
        vkDestroyInstance(inst, nullptr);
        stats.error_message = "No Vulkan-capable GPU found.";
        return stats;
    }
    std::vector<VkPhysicalDevice> pds(pd_count);
    vkEnumeratePhysicalDevices(inst, &pd_count, pds.data());
    VkPhysicalDevice pd = pds[0];
    for (auto d : pds) {
        VkPhysicalDeviceProperties pr = {};
        vkGetPhysicalDeviceProperties(d, &pr);
        if (pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { pd = d; break; }
    }
    VkPhysicalDeviceProperties pd_props = {};
    vkGetPhysicalDeviceProperties(pd, &pd_props);
    stats.gl_renderer = std::string(pd_props.deviceName) + " (Vulkan)";
    VkPhysicalDeviceMemoryProperties mem_props = {};
    vkGetPhysicalDeviceMemoryProperties(pd, &mem_props);

    // 3. Graphics queue family
    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, nullptr);
    std::vector<VkQueueFamilyProperties> qfs(qf_count);
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, qfs.data());
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_count; ++i) {
        if (qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { qf = i; break; }
    }

    // 4. Logical device
    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = {};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = qf; qci.queueCount = 1; qci.pQueuePriorities = &qprio;
    VkPhysicalDeviceFeatures feats = {};
    VkDeviceCreateInfo dci = {};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.pEnabledFeatures = &feats;
    VkDevice dev = VK_NULL_HANDLE;
    if (vkCreateDevice(pd, &dci, nullptr, &dev) != VK_SUCCESS) {
        vkDestroyInstance(inst, nullptr);
        stats.error_message = "vkCreateDevice failed.";
        return stats;
    }
    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(dev, qf, 0, &queue);

    // Buffer helper
    auto create_buf = [&](VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags mp, bool map_it = false) -> VkBuf {
        VkBuf b;
        VkBufferCreateInfo bci = {};
        bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bci.size = size; bci.usage = usage; bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        vkCreateBuffer(dev, &bci, nullptr, &b.buf);
        VkMemoryRequirements mr = {};
        vkGetBufferMemoryRequirements(dev, b.buf, &mr);
        VkMemoryAllocateInfo mai = {};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = find_mem_type(mem_props, mr.memoryTypeBits, mp);
        vkAllocateMemory(dev, &mai, nullptr, &b.mem);
        vkBindBufferMemory(dev, b.buf, b.mem, 0);
        if (map_it) vkMapMemory(dev, b.mem, 0, size, 0, &b.mapped);
        return b;
    };
    auto destroy_buf = [&](VkBuf& b) {
        if (b.mapped) { vkUnmapMemory(dev, b.mem); b.mapped = nullptr; }
        if (b.buf) { vkDestroyBuffer(dev, b.buf, nullptr); b.buf = VK_NULL_HANDLE; }
        if (b.mem) { vkFreeMemory(dev, b.mem, nullptr); b.mem = VK_NULL_HANDLE; }
    };

    // 5. Command Pool, Buffer, Fence
    VkCommandPoolCreateInfo cpci = {};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.queueFamilyIndex = qf;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool cmd_pool = VK_NULL_HANDLE;
    vkCreateCommandPool(dev, &cpci, nullptr, &cmd_pool);
    VkCommandBufferAllocateInfo cbai = {};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = cmd_pool; cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cbai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(dev, &cbai, &cmd);
    VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    VkFence fence = VK_NULL_HANDLE;
    vkCreateFence(dev, &fci, nullptr, &fence);

    // 6. Offscreen Color Image (RGBA8) + Depth Image (D32_SFLOAT) + Readback Buffer
    auto create_img = [&](VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                          VkImage& img, VkDeviceMemory& mem, VkImageView& view) {
        VkImageCreateInfo ci = {};
        ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ci.imageType = VK_IMAGE_TYPE_2D; ci.format = fmt;
        ci.extent = {(uint32_t)out_w, (uint32_t)out_h, 1};
        ci.mipLevels = 1; ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL; ci.usage = usage;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vkCreateImage(dev, &ci, nullptr, &img);
        VkMemoryRequirements mr = {}; vkGetImageMemoryRequirements(dev, img, &mr);
        VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, mr.size,
                                    find_mem_type(mem_props, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
        vkAllocateMemory(dev, &mai, nullptr, &mem);
        vkBindImageMemory(dev, img, mem, 0);
        VkImageViewCreateInfo vci = {};
        vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vci.image = img; vci.viewType = VK_IMAGE_VIEW_TYPE_2D; vci.format = fmt;
        vci.subresourceRange = {aspect, 0, 1, 0, 1};
        vkCreateImageView(dev, &vci, nullptr, &view);
    };
    VkImage color_img, depth_img; VkDeviceMemory color_mem, depth_mem; VkImageView color_view, depth_view;
    create_img(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
               VK_IMAGE_ASPECT_COLOR_BIT, color_img, color_mem, color_view);
    create_img(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
               VK_IMAGE_ASPECT_DEPTH_BIT, depth_img, depth_mem, depth_view);
    VkDeviceSize frame_bytes = (VkDeviceSize)out_w * out_h * 4;
    VkMemoryPropertyFlags rb_flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0; i < mem_props.memoryTypeCount; ++i) {
        if ((mem_props.memoryTypes[i].propertyFlags & (rb_flags | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) ==
            (rb_flags | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) {
            rb_flags |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            break;
        }
    }
    VkBuf readback = create_buf(frame_bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, rb_flags, true);

    // 7. RenderPass + Framebuffer
    VkAttachmentDescription atts[2] = {};
    atts[0].format = VK_FORMAT_R8G8B8A8_UNORM; atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; atts[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    atts[1].format = VK_FORMAT_D32_SFLOAT; atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference cref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference dref = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &cref; sub.pDepthStencilAttachment = &dref;
    VkRenderPassCreateInfo rpci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sub, 0, nullptr};
    VkRenderPass rp_vk = VK_NULL_HANDLE;
    vkCreateRenderPass(dev, &rpci, nullptr, &rp_vk);
    VkImageView fb_atts[2] = {color_view, depth_view};
    VkFramebufferCreateInfo fbci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, rp_vk, 2, fb_atts, (uint32_t)out_w, (uint32_t)out_h, 1};
    VkFramebuffer fb = VK_NULL_HANDLE;
    vkCreateFramebuffer(dev, &fbci, nullptr, &fb);

    // 8. Descriptors & Pipeline Layouts
    VkDescriptorPoolSize dps[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 256},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32}
    };
    VkDescriptorPoolCreateInfo dpci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 64, 2, dps};
    VkDescriptorPool dpool = VK_NULL_HANDLE;
    vkCreateDescriptorPool(dev, &dpci, nullptr, &dpool);

    VkDescriptorSetLayoutBinding ubo_b = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo ubo_lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &ubo_b};
    VkDescriptorSetLayout dsl_ubo = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(dev, &ubo_lci, nullptr, &dsl_ubo);

    VkDescriptorSetLayoutBinding tex_b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo tex_lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &tex_b};
    VkDescriptorSetLayout dsl_tex = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(dev, &tex_lci, nullptr, &dsl_tex);

    VkSamplerCreateInfo sci = {};
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler sampler = VK_NULL_HANDLE;
    vkCreateSampler(dev, &sci, nullptr, &sampler);

    // Pipeline layouts
    VkPushConstantRange qpc = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(QuadPC)};
    VkPipelineLayoutCreateInfo pl_shape_ci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 0, nullptr, 1, &qpc};
    VkPipelineLayout pl_shape = VK_NULL_HANDLE; vkCreatePipelineLayout(dev, &pl_shape_ci, nullptr, &pl_shape);

    VkPushConstantRange tpc = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(TextPC)};
    VkPipelineLayoutCreateInfo pl_text_ci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &dsl_tex, 1, &tpc};
    VkPipelineLayout pl_text = VK_NULL_HANDLE; vkCreatePipelineLayout(dev, &pl_text_ci, nullptr, &pl_text);

    VkPipelineLayoutCreateInfo pl_3d_ci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &dsl_ubo, 0, nullptr};
    VkPipelineLayout pl_3d = VK_NULL_HANDLE; vkCreatePipelineLayout(dev, &pl_3d_ci, nullptr, &pl_3d);

    // 9. Shader Modules & Graphics Pipelines
    VkShaderModule sm_qv = make_shader_mod(dev, vkspv::k_quad_vert, vkspv::k_quad_vert_size);
    VkShaderModule sm_sf = make_shader_mod(dev, vkspv::k_shape_frag, vkspv::k_shape_frag_size);
    VkShaderModule sm_tv = make_shader_mod(dev, vkspv::k_text_vert, vkspv::k_text_vert_size);
    VkShaderModule sm_tf = make_shader_mod(dev, vkspv::k_text_frag, vkspv::k_text_frag_size);
    VkShaderModule sm_mv = make_shader_mod(dev, vkspv::k_mesh3d_vert, vkspv::k_mesh3d_vert_size);
    VkShaderModule sm_mf = make_shader_mod(dev, vkspv::k_mesh3d_frag, vkspv::k_mesh3d_frag_size);

    auto make_pipe = [&](VkShaderModule vs, VkShaderModule fs, VkPipelineLayout layout, bool is_3d, bool wire) -> VkPipeline {
        VkPipelineShaderStageCreateInfo stages[2] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr}
        };
        VkVertexInputBindingDescription bind = {0, is_3d ? (uint32_t)sizeof(Vertex3D) : 16u, VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attr_2d[2] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 8}
        };
        VkVertexInputAttributeDescription attr_3d[3] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}, {2, 0, VK_FORMAT_R32G32_SFLOAT, 24}
        };
        VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0,
            1, &bind, is_3d ? 3u : 2u, is_3d ? attr_3d : attr_2d};
        VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0,
            VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
        VkViewport vp = {0, 0, (float)out_w, (float)out_h, 0.0f, 1.0f};
        VkRect2D sc = {{0, 0}, {(uint32_t)out_w, (uint32_t)out_h}};
        VkPipelineViewportStateCreateInfo vps = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, &vp, 1, &sc};
        VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, nullptr, 0,
            VK_FALSE, VK_FALSE, wire ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE,
            VK_FRONT_FACE_COUNTER_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f};
        VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, nullptr, 0,
            VK_SAMPLE_COUNT_1_BIT, VK_FALSE, 0, nullptr, VK_FALSE, VK_FALSE};
        VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, nullptr, 0,
            is_3d ? VK_TRUE : VK_FALSE, is_3d ? VK_TRUE : VK_FALSE, VK_COMPARE_OP_LESS,
            VK_FALSE, VK_FALSE, {}, {}, 0, 1};
        VkPipelineColorBlendAttachmentState cba = {};
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.alphaBlendOp = VK_BLEND_OP_ADD;
        cba.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0,
            VK_FALSE, VK_LOGIC_OP_COPY, 1, &cba, {0,0,0,0}};
        VkGraphicsPipelineCreateInfo gci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, nullptr, 0, 2, stages,
            &vi, &ia, nullptr, &vps, &rs, &ms, &ds, &cb, nullptr, layout, rp_vk, 0, VK_NULL_HANDLE, -1};
        VkPipeline pipe = VK_NULL_HANDLE;
        vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, nullptr, &pipe);
        return pipe;
    };

    VkPipeline pipe_shape = make_pipe(sm_qv, sm_sf, pl_shape, false, false);
    VkPipeline pipe_text  = make_pipe(sm_tv, sm_tf, pl_text,  false, false);
    VkPipeline pipe_3d    = make_pipe(sm_mv, sm_mf, pl_3d,    true,  false);
    VkPipeline pipe_3d_w  = make_pipe(sm_mv, sm_mf, pl_3d,    true,  true);

    // 10. Buffers: static quad VB, dynamic UBO ring (4 MB), dynamic text VB (4 MB)
    const float qv[] = {-0.5f,-0.5f,0,0, 0.5f,-0.5f,1,0, 0.5f,0.5f,1,1, -0.5f,-0.5f,0,0, 0.5f,0.5f,1,1, -0.5f,0.5f,0,1};
    VkBuf quad_vb = create_buf(sizeof(qv), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
    std::memcpy(quad_vb.mapped, qv, sizeof(qv));

    uint32_t ubo_align = std::max<uint32_t>(256u, (uint32_t)pd_props.limits.minUniformBufferOffsetAlignment);
    uint32_t ubo_stride = ((uint32_t)sizeof(MeshUBO) + ubo_align - 1u) & ~(ubo_align - 1u);
    VkBuf ubo_buf = create_buf((VkDeviceSize)ubo_stride * 1024, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);

    VkDescriptorSetAllocateInfo ubo_dsai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpool, 1, &dsl_ubo};
    VkDescriptorSet ds_ubo = VK_NULL_HANDLE;
    vkAllocateDescriptorSets(dev, &ubo_dsai, &ds_ubo);
    VkDescriptorBufferInfo dbi = {ubo_buf.buf, 0, sizeof(MeshUBO)};
    VkWriteDescriptorSet wds = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, ds_ubo, 0, 0, 1,
                                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &dbi, nullptr};
    vkUpdateDescriptorSets(dev, 1, &wds, 0, nullptr);

    VkBuf text_vb = create_buf(4u * 1024u * 1024u, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);

    // Scale 2D coords if output resolution differs from .lv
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

    // Preload meshes & fonts
    std::unordered_map<std::string, VkMesh> mesh_cache;
    std::unordered_map<std::string, VkFont> font_cache;
    std::string sys_font = FontAtlas::find_system_font();

    auto get_mesh = [&](const Element& elem) -> VkMesh* {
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
        VkMesh vm;
        if (!md.vertices.empty() && !md.indices.empty()) {
            VkDeviceSize vbs = md.vertices.size() * sizeof(Vertex3D);
            VkDeviceSize ibs = md.indices.size() * sizeof(uint32_t);
            vm.vb = create_buf(vbs, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
            vm.ib = create_buf(ibs, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
            std::memcpy(vm.vb.mapped, md.vertices.data(), vbs);
            std::memcpy(vm.ib.mapped, md.indices.data(), ibs);
            vm.index_count = (uint32_t)md.indices.size();
        }
        return &mesh_cache.emplace(key, std::move(vm)).first->second;
    };

    for (const auto& e : rp.elements) {
        if (is_3d_type(e.type)) {
            get_mesh(e);
        } else if (e.type == ElementType::Text) {
            std::string fp = e.font.empty() ? (rp.default_font.empty() ? sys_font : resolve_asset_path(rp.base_dir, rp.default_font))
                                            : resolve_asset_path(rp.base_dir, e.font);
            if (font_cache.find(fp) == font_cache.end()) {
                VkFont f;
                if (f.load(fp, 64.0f)) {
                    VkImageCreateInfo ci = {};
                    ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
                    ci.imageType = VK_IMAGE_TYPE_2D; ci.format = VK_FORMAT_R8_UNORM;
                    ci.extent = {(uint32_t)f.aw, (uint32_t)f.ah, 1};
                    ci.mipLevels = 1; ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT;
                    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
                    ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                    vkCreateImage(dev, &ci, nullptr, &f.image);
                    VkMemoryRequirements mr = {}; vkGetImageMemoryRequirements(dev, f.image, &mr);
                    VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, mr.size,
                        find_mem_type(mem_props, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
                    vkAllocateMemory(dev, &mai, nullptr, &f.mem);
                    vkBindImageMemory(dev, f.image, f.mem, 0);
                    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, f.image,
                        VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8_UNORM, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
                    vkCreateImageView(dev, &vci, nullptr, &f.view);

                    VkBuf stag = create_buf((VkDeviceSize)f.aw * f.ah, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
                    std::memcpy(stag.mapped, f.pixels.data(), (size_t)f.aw * f.ah);

                    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
                    vkResetCommandBuffer(cmd, 0); vkBeginCommandBuffer(cmd, &bi);
                    VkImageMemoryBarrier b1 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                        f.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
                    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b1);
                    VkBufferImageCopy bic = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0,0,0}, {(uint32_t)f.aw, (uint32_t)f.ah, 1}};
                    vkCmdCopyBufferToImage(cmd, stag.buf, f.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
                    VkImageMemoryBarrier b2 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                        f.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
                    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b2);
                    vkEndCommandBuffer(cmd);
                    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd, 0, nullptr};
                    vkResetFences(dev, 1, &fence);
                    vkQueueSubmit(queue, 1, &si, fence);
                    vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
                    destroy_buf(stag);

                    VkDescriptorSetAllocateInfo dsai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpool, 1, &dsl_tex};
                    vkAllocateDescriptorSets(dev, &dsai, &f.dset);
                    VkDescriptorImageInfo dii = {sampler, f.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                    VkWriteDescriptorSet wf = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, f.dset, 0, 0, 1,
                        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dii, nullptr, nullptr};
                    vkUpdateDescriptorSets(dev, 1, &wf, 0, nullptr);
                }
                font_cache.emplace(fp, std::move(f));
            }
        }
    }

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

    float ortho[16];
    vk_build_ortho(ortho, out_w, out_h);

    auto draw_quad = [&](float cx, float cy, float w, float h, float rot_deg, float radius, int kind,
                         const Color& c1, const Color& c2, float grad_deg, float sw, const Color& sc, float opacity) {
        QuadPC pc = {};
        std::memcpy(pc.proj, ortho, sizeof(ortho));
        pc.center[0]=cx; pc.center[1]=cy; pc.size[0]=w+2.0f; pc.size[1]=h+2.0f;
        pc.rotation = rot_deg * kPi / 180.0f; pc.radius = radius; pc.shape_kind = kind;
        pc.grad_angle = grad_deg * kPi / 180.0f;
        pc.color1[0]=c1.r; pc.color1[1]=c1.g; pc.color1[2]=c1.b; pc.color1[3]=c1.a;
        pc.color2[0]=c2.r; pc.color2[1]=c2.g; pc.color2[2]=c2.b; pc.color2[3]=c2.a;
        pc.stroke_color[0]=sc.r; pc.stroke_color[1]=sc.g; pc.stroke_color[2]=sc.b; pc.stroke_color[3]=sc.a;
        pc.stroke_width = sw; pc.opacity = opacity;
        pc.uv_rect[0]=0; pc.uv_rect[1]=0; pc.uv_rect[2]=1; pc.uv_rect[3]=1;
        VkDeviceSize off = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_shape);
        vkCmdPushConstants(cmd, pl_shape, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        vkCmdBindVertexBuffers(cmd, 0, 1, &quad_vb.buf, &off);
        vkCmdDraw(cmd, 6, 1, 0, 0);
    };

    auto t0 = std::chrono::steady_clock::now();
    bool write_ok = true;

    for (int frame = 0; frame < total_frames; ++frame) {
        double time_sec = static_cast<double>(frame) / static_cast<double>(fps);
        uint32_t ubo_idx = 0;
        VkDeviceSize text_cursor = 0;

        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        vkBeginCommandBuffer(cmd, &bi);

        VkClearValue cvs[2] = {};
        cvs[0].color = {{rp.background.r, rp.background.g, rp.background.b, rp.background.a}};
        cvs[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, rp_vk, fb,
                                     {{0,0}, {(uint32_t)out_w, (uint32_t)out_h}}, 2, cvs};
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);

        if (rp.background2.has_value()) {
            draw_quad(out_w*0.5f, out_h*0.5f, (float)out_w, (float)out_h, 0, 0, 0,
                      rp.background, *rp.background2, rp.background_angle, 0, rp.background, 1.0f);
        }

        // Pass 1: 3D
        EvaluatedCamera cam = evaluate_camera(rp.camera, time_sec);
        float aspect = (float)out_w / std::max(1.0f, (float)out_h);
        m3d::Mat4 vp3d = m3d::Mat4::multiply(vk_perspective(cam.fov, aspect, cam.near_plane, cam.far_plane),
                                             m3d::Mat4::look_at(cam.pos, cam.target, cam.up));
        for (const auto& elem : rp.elements) {
            if (!is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end || ubo_idx >= 1024) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;
            VkMesh* m = get_mesh(elem);
            if (!m || m->index_count == 0) continue;

            m3d::Mat4 model = m3d::Mat4::trs(ev.pos, ev.rot, ev.scale3);
            MeshUBO ubo = {};
            std::memcpy(ubo.model, model.m, sizeof(model.m));
            std::memcpy(ubo.view_proj, vp3d.m, sizeof(vp3d.m));
            ubo.cam_pos_ambient[0]=cam.pos.x; ubo.cam_pos_ambient[1]=cam.pos.y; ubo.cam_pos_ambient[2]=cam.pos.z; ubo.cam_pos_ambient[3]=rp.ambient;
            ubo.albedo[0]=ev.color.r; ubo.albedo[1]=ev.color.g; ubo.albedo[2]=ev.color.b; ubo.albedo[3]=ev.color.a;
            int lc = std::min(4, (int)rp.lights.size());
            ubo.mat_params[0]=ev.metallic; ubo.mat_params[1]=ev.roughness; ubo.mat_params[2]=ev.opacity; ubo.mat_params[3]=(float)lc;
            Color em = elem.emissive.value_or(Color{0,0,0,1});
            float es = elem.emissive.has_value() ? ev.emissive_strength : 0.0f;
            ubo.emissive[0]=em.r*es; ubo.emissive[1]=em.g*es; ubo.emissive[2]=em.b*es;
            for (int li = 0; li < lc; ++li) {
                const auto& l = rp.lights[li];
                ubo.light_pos[li][0]=l.pos.x; ubo.light_pos[li][1]=l.pos.y; ubo.light_pos[li][2]=l.pos.z; ubo.light_pos[li][3]=l.is_point ? 1.0f : 0.0f;
                ubo.light_color[li][0]=l.color.r*l.intensity; ubo.light_color[li][1]=l.color.g*l.intensity; ubo.light_color[li][2]=l.color.b*l.intensity;
            }
            uint32_t dyn_off = ubo_idx++ * ubo_stride;
            std::memcpy(static_cast<unsigned char*>(ubo_buf.mapped) + dyn_off, &ubo, sizeof(ubo));

            VkDeviceSize vb_off = 0;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, elem.wireframe ? pipe_3d_w : pipe_3d);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl_3d, 0, 1, &ds_ubo, 1, &dyn_off);
            vkCmdBindVertexBuffers(cmd, 0, 1, &m->vb.buf, &vb_off);
            vkCmdBindIndexBuffer(cmd, m->ib.buf, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, m->index_count, 1, 0, 0, 0);
        }

        // Pass 2: 2D overlays
        for (const auto& elem : rp.elements) {
            if (is_3d_type(elem.type) || time_sec < elem.start || time_sec > elem.end) continue;
            EvaluatedElement ev = evaluate_element(elem, time_sec);
            if (ev.opacity <= 0.001f) continue;

            if (elem.type == ElementType::Rect || elem.type == ElementType::RoundedRect) {
                float w = ev.w * ev.scale, h = ev.h * ev.scale, cx=0, cy=0;
                vk_anchor_center(elem.anchor, ev.x, ev.y, w, h, cx, cy);
                draw_quad(cx, cy, w, h, ev.rotation, ev.radius * ev.scale, 0,
                          ev.color, ev.color2.value_or(ev.color), elem.gradient_angle,
                          ev.stroke_width * ev.scale, elem.stroke_color, ev.opacity);
            } else if (elem.type == ElementType::Circle) {
                float d = ev.r * 2.0f * ev.scale, cx=0, cy=0;
                vk_anchor_center(elem.anchor, ev.x, ev.y, d, d, cx, cy);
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
                VkDeviceSize vb_bytes = verts.size() * sizeof(float);
                if (text_cursor + vb_bytes > 4u * 1024u * 1024u) continue;
                std::memcpy(static_cast<unsigned char*>(text_vb.mapped) + text_cursor, verts.data(), vb_bytes);
                TextPC pc = {};
                std::memcpy(pc.proj, ortho, sizeof(ortho));
                pc.pivot[0]=sx+max_lw*0.5f; pc.pivot[1]=sy+total_h*0.5f;
                pc.rotation = ev.rotation * kPi / 180.0f; pc.opacity = ev.opacity;
                pc.color[0]=ev.color.r; pc.color[1]=ev.color.g; pc.color[2]=ev.color.b; pc.color[3]=ev.color.a;
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_text);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl_text, 0, 1, &f.dset, 0, nullptr);
                vkCmdPushConstants(cmd, pl_text, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
                vkCmdBindVertexBuffers(cmd, 0, 1, &text_vb.buf, &text_cursor);
                vkCmdDraw(cmd, (uint32_t)(verts.size() / 4), 1, 0, 0);
                text_cursor += (vb_bytes + 15u) & ~15u;
            }
        }

        vkCmdEndRenderPass(cmd);

        VkBufferImageCopy copy = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0,0,0}, {(uint32_t)out_w, (uint32_t)out_h, 1}};
        vkCmdCopyImageToBuffer(cmd, color_img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buf, 1, &copy);
        vkEndCommandBuffer(cmd);

        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd, 0, nullptr};
        vkResetFences(dev, 1, &fence);
        vkQueueSubmit(queue, 1, &si, fence);
        vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);

        if (!encoder.write_frame(static_cast<const unsigned char*>(readback.mapped), frame_bytes)) {
            write_ok = false;
            break;
        }
        if (!cfg.json_output && (frame % std::max(1, fps / 2) == 0 || frame + 1 == total_frames)) {
            int pct = static_cast<int>(std::round(100.0 * (frame + 1) / total_frames));
            std::cerr << "\r[vcli vk] Rendering " << (frame + 1) << "/" << total_frames << " (" << pct << "%)" << std::flush;
        }
    }

    bool close_ok = encoder.close();
    auto t1 = std::chrono::steady_clock::now();
    stats.elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    stats.render_fps = (stats.elapsed_sec > 1e-6) ? (total_frames / stats.elapsed_sec) : 0.0;
    if (!cfg.json_output) std::cerr << "\n";

    // Cleanup
    vkDeviceWaitIdle(dev);
    for (auto& [k, m] : mesh_cache) { destroy_buf(m.vb); destroy_buf(m.ib); }
    for (auto& [k, f] : font_cache) {
        if (f.view) vkDestroyImageView(dev, f.view, nullptr);
        if (f.image) vkDestroyImage(dev, f.image, nullptr);
        if (f.mem) vkFreeMemory(dev, f.mem, nullptr);
    }
    destroy_buf(quad_vb); destroy_buf(ubo_buf); destroy_buf(text_vb); destroy_buf(readback);
    vkDestroyPipeline(dev, pipe_shape, nullptr); vkDestroyPipeline(dev, pipe_text, nullptr);
    vkDestroyPipeline(dev, pipe_3d, nullptr); vkDestroyPipeline(dev, pipe_3d_w, nullptr);
    vkDestroyShaderModule(dev, sm_qv, nullptr); vkDestroyShaderModule(dev, sm_sf, nullptr);
    vkDestroyShaderModule(dev, sm_tv, nullptr); vkDestroyShaderModule(dev, sm_tf, nullptr);
    vkDestroyShaderModule(dev, sm_mv, nullptr); vkDestroyShaderModule(dev, sm_mf, nullptr);
    vkDestroyPipelineLayout(dev, pl_shape, nullptr); vkDestroyPipelineLayout(dev, pl_text, nullptr); vkDestroyPipelineLayout(dev, pl_3d, nullptr);
    vkDestroySampler(dev, sampler, nullptr);
    vkDestroyDescriptorSetLayout(dev, dsl_ubo, nullptr); vkDestroyDescriptorSetLayout(dev, dsl_tex, nullptr);
    vkDestroyDescriptorPool(dev, dpool, nullptr);
    vkDestroyFramebuffer(dev, fb, nullptr); vkDestroyRenderPass(dev, rp_vk, nullptr);
    vkDestroyImageView(dev, color_view, nullptr); vkDestroyImage(dev, color_img, nullptr); vkFreeMemory(dev, color_mem, nullptr);
    vkDestroyImageView(dev, depth_view, nullptr); vkDestroyImage(dev, depth_img, nullptr); vkFreeMemory(dev, depth_mem, nullptr);
    vkDestroyFence(dev, fence, nullptr); vkDestroyCommandPool(dev, cmd_pool, nullptr);
    vkDestroyDevice(dev, nullptr); vkDestroyInstance(inst, nullptr);

    if (!write_ok || !close_ok) {
        stats.error_message = "FFmpeg encoding failed during Vulkan render.";
        return stats;
    }
    stats.ok = true;
    return stats;
}

} // namespace lv

#endif // LV_ENABLE_VULKAN
