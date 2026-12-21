cmake_minimum_required(VERSION 3.16)
project(libvideo VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# Cross-platform windowing + OpenGL context (GLFW 3.4, static, minimal build)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(glfw)

find_package(OpenGL REQUIRED)

# Optional Vulkan SDK auto-detection (Windows C:/VulkanSDK/* fallback when VULKAN_SDK env is unset)
if(NOT DEFINED ENV{VULKAN_SDK} AND WIN32 AND EXISTS "C:/VulkanSDK")
    file(GLOB _lv_vk_dirs "C:/VulkanSDK/*")
    list(SORT _lv_vk_dirs ORDER DESCENDING)
    if(_lv_vk_dirs)
        list(GET _lv_vk_dirs 0 _lv_vk_sdk)
        set(ENV{VULKAN_SDK} "${_lv_vk_sdk}")
    endif()
endif()
find_package(Vulkan QUIET)

add_executable(vcli
    src/cli/main.cpp
    src/core/app.cpp
    src/core/backend.cpp
    src/core/encoder.cpp
    src/core/font_atlas.cpp
    src/core/mesh3d.cpp
    src/core/scene.cpp
    src/backends/opengl/gl_loader.cpp
    src/backends/opengl/renderer.cpp
    src/backends/dx/renderer_dx11.cpp
    src/backends/dx/renderer_dx12.cpp
    src/backends/vulkan/renderer_vk.cpp
    third_party/ufbx.c
)

target_include_directories(vcli PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/cli
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backends/opengl
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backends/dx
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backends/vulkan
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backends/metal
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(Vulkan_FOUND)
    message(STATUS "Vulkan SDK found: ${Vulkan_INCLUDE_DIRS} — enabling native Vulkan backend")
    target_compile_definitions(vcli PRIVATE LV_ENABLE_VULKAN=1)
    target_include_directories(vcli PRIVATE ${Vulkan_INCLUDE_DIRS})
    target_link_libraries(vcli PRIVATE Vulkan::Vulkan)
endif()

target_link_libraries(vcli PRIVATE glfw OpenGL::GL)

if(WIN32)
    target_sources(vcli PRIVATE src/assets/vcli.rc)
    target_link_libraries(vcli PRIVATE gdi32 user32 shell32 d3d11 d3d12 dxgi d3dcompiler)
    if(MINGW)
        target_link_options(vcli PRIVATE -static-libgcc -static-libstdc++)
    endif()
elseif(APPLE)
    enable_language(OBJCXX)
    target_sources(vcli PRIVATE src/backends/metal/renderer_metal.mm)
    target_compile_definitions(vcli PRIVATE LV_ENABLE_METAL=1)
    set_source_files_properties(src/backends/metal/renderer_metal.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(vcli PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreVideo"
        "-framework OpenGL"
        "-framework Metal"
        "-framework Foundation"
    )
    message(STATUS "macOS detected — enabling native Apple Metal backend")
else()
    target_link_libraries(vcli PRIVATE dl pthread m)
endif()

if(MSVC)
    target_compile_options(vcli PRIVATE /W4 /O2 /utf-8)
    set_source_files_properties(third_party/ufbx.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    target_compile_options(vcli PRIVATE -Wall -Wextra -Wno-unused-parameter -O3)
    set_source_files_properties(third_party/ufbx.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

install(TARGETS vcli RUNTIME DESTINATION bin)

# Companion CLI tool: vcutter (peak-motion middle-frame splitter & ZIP packager)
add_executable(vcutter src/vcutter/vcutter_main.cpp)
target_include_directories(vcutter PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
if(WIN32)
    target_sources(vcutter PRIVATE src/assets/vcutter.rc)
endif()
if(WIN32 AND MINGW)
    target_link_options(vcutter PRIVATE -static-libgcc -static-libstdc++)
endif()
if(MSVC)
    target_compile_options(vcutter PRIVATE /W4 /O2 /utf-8)
else()
    target_compile_options(vcutter PRIVATE -Wall -Wextra -O3)
endif()
install(TARGETS vcutter RUNTIME DESTINATION bin)
