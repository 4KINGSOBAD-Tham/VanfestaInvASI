cmake_minimum_required(VERSION 3.20)
project(VanfestaInv LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)

# 1. Dear ImGui
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(imgui)

# 2. RakHook (0.3DL-R1 & 0.3.7 RakNet hooker + MinHook)
set(RAKHOOK_INSTALL OFF CACHE BOOL "" FORCE)
set(RAKHOOK_EXAMPLE OFF CACHE BOOL "" FORCE)
set(RAKHOOK_TESTS OFF CACHE BOOL "" FORCE)
set(RAKHOOK_WRAPPER_CYANIDE OFF CACHE BOOL "" FORCE)
set(RAKHOOK_WRAPPER_KTHOOK OFF CACHE BOOL "" FORCE)
set(RAKHOOK_WRAPPER_MINHOOK ON CACHE BOOL "" FORCE)

FetchContent_Declare(
    rakhook
    GIT_REPOSITORY https://github.com/imring/RakHook.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(rakhook)

# 3. stb_image (PNG loader without DirectX SDK dependency)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(stb)

add_library(VanfestaInv SHARED
    src/main.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx9.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
)

set_target_properties(VanfestaInv PROPERTIES
    OUTPUT_NAME "VanfestaInv"
    SUFFIX ".asi"
    PREFIX ""
)

target_include_directories(VanfestaInv PRIVATE
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${stb_SOURCE_DIR}
)

target_compile_definitions(VanfestaInv PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

target_compile_options(VanfestaInv PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/utf-8>
)

target_link_libraries(VanfestaInv PRIVATE
    rakhook::rakhook
    minhook
    d3d9
    dinput8
    dxguid
)
