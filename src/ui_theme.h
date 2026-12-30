// VEXORA Emulator - BlueStacks 5 inspired dark gaming theme + vector icon set.
#pragma once
#include "imgui.h"

namespace vx::theme {

// MSI App Player / BlueStacks 5 inspired dark gaming theme.
// Palette: graphite/charcoal surfaces + MSI red accent + cool blue highlight.
inline constexpr ImU32 kBg = IM_COL32(0x10, 0x12, 0x17, 255);
inline constexpr ImU32 kBgDeep = IM_COL32(0x08, 0x0A, 0x0E, 255);
inline constexpr ImU32 kSidebar = IM_COL32(0x14, 0x17, 0x1D, 255);
inline constexpr ImU32 kPanel = IM_COL32(0x16, 0x1A, 0x22, 255);
inline constexpr ImU32 kPanelAlt = IM_COL32(0x1E, 0x23, 0x2E, 255);
inline constexpr ImU32 kHover = IM_COL32(0x2A, 0x31, 0x3F, 255);
inline constexpr ImU32 kBorder = IM_COL32(0x28, 0x2F, 0x3C, 255);
inline constexpr ImU32 kText = IM_COL32(0xEE, 0xF1, 0xF6, 255);
inline constexpr ImU32 kTextDim = IM_COL32(0x93, 0x9C, 0xAF, 255);
inline constexpr ImU32 kTextFaint = IM_COL32(0x60, 0x68, 0x7A, 255);
inline constexpr ImU32 kOrange = IM_COL32(0xFF, 0x2D, 0x3F, 255);  // MSI red accent
inline constexpr ImU32 kOrangeSoft = IM_COL32(0xFF, 0x2D, 0x3F, 48);
inline constexpr ImU32 kBlue = IM_COL32(0x3B, 0x9E, 0xFF, 255);
inline constexpr ImU32 kBlueSoft = IM_COL32(0x3B, 0x9E, 0xFF, 44);
inline constexpr ImU32 kGreen = IM_COL32(0x2E, 0xD3, 0x8B, 255);
inline constexpr ImU32 kRed = IM_COL32(0xFF, 0x55, 0x5F, 255);
inline constexpr ImU32 kWarn = IM_COL32(0xFF, 0xC2, 0x4B, 255);

ImVec4 ToVec4(ImU32 color, float alpha = -1.0f);
ImU32 WithAlpha(ImU32 color, int alpha);

enum class Icon {
  Keymap, Apk, Camera, VolumeUp, VolumeDown, Rotate, Shake, Gear,
  Back, Home, Recents, Play, Stop, Minimize, Maximize, Restore, Close,
  Check, Warning, Info, Log, Engine, Save, Target, Aim, Dpad, Tap, Trash,
  ChevronDown, Cpu, Memory, Monitor, Bolt, Fullscreen, FullscreenExit
};

// Applies VEXORA style (colors, rounding, padding, borders) to the current ImGui context.
void ApplyStyle();

// Loads Segoe UI / Consolas from C:\Windows\Fonts (falls back to the built-in font).
void LoadFonts(float scale);

ImFont* FontUi();
ImFont* FontBold();
ImFont* FontTitle();
ImFont* FontMono();

// Vector icon primitives drawn on the ImDrawList (no image assets required).
// `center` and `size` are in screen pixels; the icon fits a size x size box.
void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color, float thickness = 1.7f);
void DrawLogo(ImDrawList* dl, ImVec2 center, float size);

// Shared controls.
bool AccentButton(const char* label, ImVec2 size = ImVec2(0, 0), ImU32 accent = kOrange, bool enabled = true);
bool GhostButton(const char* label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
bool DangerButton(const char* label, ImVec2 size = ImVec2(0, 0));
// 40x40 sidebar button with active accent bar and hover tooltip.
bool SidebarButton(const char* id, Icon icon, bool active, const char* tooltip, bool enabled = true);
// Small pill badge drawn with draw list; returns width consumed.
float DrawPill(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 dot, ImU32 textColor, ImFont* font);

}  // namespace vx::theme
