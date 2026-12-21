#pragma once

#include "app.hpp"

namespace lv {

#if defined(LV_ENABLE_VULKAN)
BuildStats run_render_vulkan(const Project& project, const BuildConfig& cfg);
#endif

} // namespace lv
