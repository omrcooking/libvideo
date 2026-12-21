#pragma once

#include "app.hpp"

namespace lv {

#if defined(_WIN32)
BuildStats run_render_dx11(const Project& project, const BuildConfig& cfg);
BuildStats run_render_dx12(const Project& project, const BuildConfig& cfg);
#endif

} // namespace lv
