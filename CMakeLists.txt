cmake_minimum_required(VERSION 3.21)

project(VexoraEmulator VERSION 1.0.0 LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "VEXORA Emulator is a Windows-only frontend (Win32 + DirectX 11).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT: the shipped Vexora.exe has no VC++ redistributable dependency.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(FetchContent)

# ---- Dear ImGui -----------------------------------------------------------------
# v1.90.9 is pinned: the UI code uses the post-1.90 BeginChild(ImGuiChildFlags) API
# and the ImGuiCol_Tab* / NavHighlight names that exist in this release.
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.90.9
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
)

# ---- nlohmann/json (single header) ----------------------------------------------
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
)

FetchContent_MakeAvailable(imgui nlohmann_json)

set(IMGUI_SOURCES
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp"
)

set(VEXORA_SOURCES
    src/main.cpp
    src/ui/app.cpp
    src/core/config.cpp
    src/core/logger.cpp
    src/core/process.cpp
    src/engine/adb_bridge.cpp
    src/engine/image_manifest.cpp
    src/engine/qemu_launcher.cpp
    src/engine/whpx.cpp
    src/input/input_hook.cpp
    src/input/keymap.cpp
    src/input/keymap_engine.cpp
    src/input/raw_input.cpp
    src/input/touch_inject.cpp
    res/vexora.rc
)

add_executable(Vexora WIN32 ${VEXORA_SOURCES} ${IMGUI_SOURCES})

target_include_directories(Vexora PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
    "${nlohmann_json_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/res"
)

target_compile_definitions(Vexora PRIVATE
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
    VEXORA_VERSION="1.0.0"
    IMGUI_DEFINE_MATH_OPERATORS
)

target_compile_options(Vexora PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W3 /permissive- /utf-8 /MP /Zc:__cplusplus>
    $<$<CXX_COMPILER_ID:MSVC>:$<$<CONFIG:Release>:/GL /Gy /Gw>>
)

target_link_options(Vexora PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:$<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO>>
)

target_link_libraries(Vexora PRIVATE
    d3d11
    dxgi
    d3dcompiler
    dwmapi
    comdlg32
    comctl32
    shell32
    ole32
    shlwapi
    user32
    gdi32
    winmm
    uuid
)

# Drop the exe + PDB side by side in build/bin so packaging scripts have one path.
set_target_properties(Vexora PROPERTIES
    OUTPUT_NAME "Vexora"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Keep the executable lean (<5 MB target). The linker already ICF/REF-folds Release.
if(MSVC)
    target_link_options(Vexora PRIVATE /MANIFEST:EMBED)
endif()
