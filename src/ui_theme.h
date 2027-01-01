// VEXORA Emulator - BlueStacks-5 navy palette + thin outline vector icon set + VEXORA emblem.
#pragma once
#include "imgui.h"

namespace vx::theme {

// VEXORA palette: BlueStacks-5 storage navy chrome surfaces + white text + VEXORA red #FF2D3F.
// The chrome (top bar + right rail) is kSidebar; panels/popups are kPanel/kPanelAlt.
inline constexpr ImU32 kBg = IM_COL32(0x12, 0x14, 0x2A, 255);
inline constexpr ImU32 kBgDeep = IM_COL32(0x0E, 0x0E, 0x0E, 255);  // canvas surround
inline constexpr ImU32 kSidebar = IM_COL32(0x23, 0x26, 0x43, 255);  // top bar + right rail
inline constexpr ImU32 kPanel = IM_COL32(0x1C, 0x1F, 0x38, 255);
inline constexpr ImU32 kPanelAlt = IM_COL32(0x2A, 0x2E, 0x50, 255);
inline constexpr ImU32 kHover = IM_COL32(0x33, 0x39, 0x62, 255);
inline constexpr ImU32 kBorder = IM_COL32(0x34, 0x3A, 0x60, 255);
inline constexpr ImU32 kText = IM_COL32(0xEC, 0xEE, 0xF8, 255);
inline constexpr ImU32 kTextDim = IM_COL32(0xA2, 0xA7, 0xC9, 255);
inline constexpr ImU32 kTextFaint = IM_COL32(0x6E, 0x73, 0x96, 255);
inline constexpr ImU32 kOrange = IM_COL32(0xFF, 0x2D, 0x3F, 255);  // VEXORA red accent
inline constexpr ImU32 kOrangeSoft = IM_COL32(0xFF, 0x2D, 0x3F, 60);
inline constexpr ImU32 kBlue = IM_COL32(0x3B, 0x9E, 0xFF, 255);
inline constexpr ImU32 kBlueSoft = IM_COL32(0x3B, 0x9E, 0xFF, 44);
inline constexpr ImU32 kGreen = IM_COL32(0x2E, 0xD3, 0x8B, 255);
inline constexpr ImU32 kRed = IM_COL32(0xFF, 0x55, 0x5F, 255);
inline constexpr ImU32 kWarn = IM_COL32(0xFF, 0xC2, 0x4B, 255);
// Aliases (semantic names).
inline constexpr ImU32 kBrand = kOrange;
inline constexpr ImU32 kAccent = kOrange;

ImVec4 ToVec4(ImU32 color, float alpha = -1.0f);
ImU32 WithAlpha(ImU32 color, int alpha);

enum class Icon {
  Keymap, Apk, Camera, VolumeUp, VolumeDown, Rotate, Shake, Gear,
  Back, Home, Recents, Play, Stop, Minimize, Maximize, Restore, Close,
  Check, Warning, Info, Log, Engine, Save, Target, Aim, Dpad, Tap, Trash,
  ChevronDown, Cpu, Memory, Monitor, Bolt, Fullscreen, FullscreenExit,
  // Added for the VEXORA top bar / right rail.
  More, Wrench, Power, Restart, Volume, ChevronUp, Snapshot, Folder, Apps,
  // BlueStacks 5 right-rail parity icons.
  Record, Video, Sync, Location,
  // BlueStacks 5 top-bar / collapse controls.
  Help, Menu, Collapse, Expand
};

// Applies VEXORA style (colors, rounding, padding, borders) to the current ImGui context.
void ApplyStyle();

// Loads Segoe UI / Consolas from C:\Windows\Fonts (falls back to the built-in font).
void LoadFonts(float scale);

ImFont* FontUi();
ImFont* FontBold();
ImFont* FontTitle();
ImFont* FontMono();

// Uploads the real VEXORA emblem (src/logo_asset.h, 128x128 straight-alpha RGBA) as a
// D3D11 texture via CreateTextureRGBA. Safe to call before/after backend init: on
// failure it does nothing and DrawLogo keeps using the vector fallback. Idempotent.
void LoadAssets();
bool LogoReady();

// Vector icon primitives drawn on the ImDrawList (no image assets required).
// `center` and `size` are in screen pixels; the icon fits a size x size box.
// Stroke defaults to ~1.5px at 20px for the thin BlueStacks-5 outline look.
void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color, float thickness = 1.5f);
// Real VEXORA emblem texture when loaded (tinted), vector hexagon/V fallback otherwise.
void DrawLogo(ImDrawList* dl, ImVec2 center, float size, ImU32 tint = IM_COL32(255, 255, 255, 255));

// Shared controls.
bool AccentButton(const char* label, ImVec2 size = ImVec2(0, 0), ImU32 accent = kOrange, bool enabled = true);
bool GhostButton(const char* label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
bool DangerButton(const char* label, ImVec2 size = ImVec2(0, 0));
// 40x40 sidebar button with active accent bar and hover tooltip.
bool SidebarButton(const char* id, Icon icon, bool active, const char* tooltip, bool enabled = true);
// Small pill badge drawn with draw list; returns width consumed.
float DrawPill(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 dot, ImU32 textColor, ImFont* font);

}  // namespace vx::theme
