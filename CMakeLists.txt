cmake_minimum_required(VERSION 3.20)
project(VexoraEmulator VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# Dear ImGui (vendored by setup_engine.ps1, fetched from GitHub as fallback)
# ---------------------------------------------------------------------------
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui" CACHE PATH "Dear ImGui directory")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
  message(STATUS "third_party/imgui missing - fetching Dear ImGui v1.91.9b")
  include(FetchContent)
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(imgui)
  set(IMGUI_DIR "${imgui_SOURCE_DIR}")
endif()
message(STATUS "Dear ImGui: ${IMGUI_DIR}")

set(IMGUI_SOURCES
  "${IMGUI_DIR}/imgui.cpp"
  "${IMGUI_DIR}/imgui_draw.cpp"
  "${IMGUI_DIR}/imgui_tables.cpp"
  "${IMGUI_DIR}/imgui_widgets.cpp"
  "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
  "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp")

# ---------------------------------------------------------------------------
# VEXORA frontend
# ---------------------------------------------------------------------------
set(VEXORA_SOURCES
  src/main.cpp
  src/main_window.cpp
  src/app.cpp
  src/common.cpp
  src/proc.cpp
  src/config.cpp
  src/adb_bridge.cpp
  src/touch_injector.cpp
  src/emulator_host.cpp
  src/keymapper.cpp
  src/ui_theme.cpp
  src/sidebar.cpp
  src/overlay_ui.cpp
  src/guest_ui.cpp
  src/bs_actions.cpp
  src/nav_overlay.cpp)

# Win32 resource script: app icon id 101 (IDI_APPICON) + VERSIONINFO.
# The RC compiler resolves "vexora.ico" relative to assets/.
set(VEXORA_RC "${CMAKE_CURRENT_SOURCE_DIR}/assets/vexora.rc")

add_executable(Vexora WIN32 ${VEXORA_SOURCES} ${IMGUI_SOURCES} ${VEXORA_RC})

target_include_directories(Vexora PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/assets"
  "${IMGUI_DIR}"
  "${IMGUI_DIR}/backends")

target_link_libraries(Vexora PRIVATE
  d3d11 dxgi d3dcompiler dwmapi psapi comdlg32 shell32 ole32 advapi32 user32 gdi32)

target_compile_definitions(Vexora PRIVATE
  UNICODE _UNICODE
  IMGUI_DEFINE_MATH_OPERATORS
  NOMINMAX
  WIN32_LEAN_AND_MEAN)

if(MSVC)
  target_compile_options(Vexora PRIVATE /utf-8 /W3 /permissive- /MP)
  # Static CRT: Vexora.exe must run standalone without VCRUNTIME140.dll.
  set_property(TARGET Vexora PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  # MinGW / clang-mingw: statically link libgcc, libstdc++, winpthread.
  target_link_options(Vexora PRIVATE -municode -static -static-libgcc -static-libstdc++)
  target_compile_options(Vexora PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

# Stage runtime data folders next to Vexora.exe so a build-tree launch works.
add_custom_command(TARGET Vexora POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/profiles" "$<TARGET_FILE_DIR:Vexora>/profiles"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:Vexora>/assets"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Vexora>/screenshots"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Vexora>/logs"
  COMMENT "Staging VEXORA runtime folders")
