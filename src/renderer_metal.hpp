#pragma once

#include "app.hpp"

namespace lv {

#if defined(__APPLE__) && defined(LV_ENABLE_METAL)
BuildStats run_render_metal(const Project& project, const BuildConfig& cfg);
#endif

} // namespace lv
