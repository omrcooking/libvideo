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

add_executable(lvc
    src/main.cpp
    src/gl_loader.cpp
    src/scene.cpp
    src/font_atlas.cpp
    src/renderer.cpp
    src/encoder.cpp
    src/app.cpp
)

target_include_directories(lvc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(lvc PRIVATE glfw OpenGL::GL)

if(WIN32)
    target_link_libraries(lvc PRIVATE gdi32 user32 shell32)
    if(MINGW)
        # Prefer static libgcc/libstdc++ so lvc.exe runs cleanly anywhere on Windows
        target_link_options(lvc PRIVATE -static-libgcc -static-libstdc++)
    endif()
elseif(APPLE)
    target_link_libraries(lvc PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreVideo"
        "-framework OpenGL"
    )
else()
    target_link_libraries(lvc PRIVATE dl pthread m)
endif()

if(MSVC)
    target_compile_options(lvc PRIVATE /W4 /O2 /utf-8)
else()
    target_compile_options(lvc PRIVATE -Wall -Wextra -Wno-unused-parameter -O3)
endif()

install(TARGETS lvc RUNTIME DESTINATION bin)
