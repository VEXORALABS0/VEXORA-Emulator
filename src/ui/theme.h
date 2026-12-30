// VEXORA Emulator — BlueStacks-5-inspired dark theme (palette + ImGui style).
#pragma once

#include <imgui.h>

namespace vexora::theme {

// --- Palette (ImU32, RGBA) -------------------------------------------------
inline constexpr ImU32 kBgDeep       = IM_COL32(10, 12, 16, 255);
inline constexpr ImU32 kBgPrimary    = IM_COL32(15, 18, 24, 255);
inline constexpr ImU32 kPanel        = IM_COL32(20, 24, 32, 255);
inline constexpr ImU32 kPanelHi      = IM_COL32(26, 31, 41, 255);
inline constexpr ImU32 kBorder       = IM_COL32(36, 42, 54, 255);
inline constexpr ImU32 kAccent       = IM_COL32(0, 170, 255, 255);
inline constexpr ImU32 kAccentHi     = IM_COL32(48, 196, 255, 255);
inline constexpr ImU32 kAccentDim    = IM_COL32(0, 120, 190, 255);
inline constexpr ImU32 kText         = IM_COL32(226, 232, 240, 255);
inline constexpr ImU32 kTextDim      = IM_COL32(132, 142, 158, 255);
inline constexpr ImU32 kTextFaint    = IM_COL32(88, 98, 112, 255);
inline constexpr ImU32 kSuccess      = IM_COL32(52, 199, 107, 255);
inline constexpr ImU32 kSuccessHi    = IM_COL32(70, 220, 125, 255);
inline constexpr ImU32 kWarn         = IM_COL32(255, 180, 0, 255);
inline constexpr ImU32 kDanger       = IM_COL32(232, 66, 66, 255);
inline constexpr ImU32 kDangerHi     = IM_COL32(248, 96, 96, 255);
inline constexpr ImU32 kMoveColor    = IM_COL32(0, 170, 255, 255);
inline constexpr ImU32 kActionColor  = IM_COL32(52, 199, 107, 255);
inline constexpr ImU32 kAimColor     = IM_COL32(255, 180, 0, 255);
inline constexpr ImU32 kSwipeColor   = IM_COL32(190, 120, 255, 255);

inline ImVec4 v4(ImU32 c) {
    return ImVec4(((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                  ((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                  ((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f,
                  ((c >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
}

inline void apply() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 8.0f;
    s.FrameRounding = 6.0f;
    s.GrabRounding = 5.0f;
    s.PopupRounding = 8.0f;
    s.ScrollbarRounding = 10.0f;
    s.TabRounding = 6.0f;
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.WindowPadding = ImVec2(12, 12);
    s.FramePadding = ImVec2(10, 6);
    s.ItemSpacing = ImVec2(10, 8);
    s.ItemInnerSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 12.0f;
    s.GrabMinSize = 10.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = v4(kText);
    c[ImGuiCol_TextDisabled] = v4(kTextFaint);
    c[ImGuiCol_WindowBg] = v4(kBgPrimary);
    c[ImGuiCol_ChildBg] = v4(kPanel);
    c[ImGuiCol_PopupBg] = ImVec4(0.07f, 0.085f, 0.11f, 0.98f);
    c[ImGuiCol_Border] = v4(kBorder);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = v4(kPanelHi);
    c[ImGuiCol_FrameBgHovered] = v4(IM_COL32(34, 40, 52, 255));
    c[ImGuiCol_FrameBgActive] = v4(IM_COL32(40, 48, 62, 255));
    c[ImGuiCol_TitleBg] = v4(kBgDeep);
    c[ImGuiCol_TitleBgActive] = v4(kBgDeep);
    c[ImGuiCol_TitleBgCollapsed] = v4(kBgDeep);
    c[ImGuiCol_MenuBarBg] = v4(kPanel);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = v4(IM_COL32(50, 58, 72, 255));
    c[ImGuiCol_ScrollbarGrabHovered] = v4(IM_COL32(70, 80, 98, 255));
    c[ImGuiCol_ScrollbarGrabActive] = v4(kAccentDim);
    c[ImGuiCol_CheckMark] = v4(kAccent);
    c[ImGuiCol_SliderGrab] = v4(kAccent);
    c[ImGuiCol_SliderGrabActive] = v4(kAccentHi);
    c[ImGuiCol_Button] = v4(kPanelHi);
    c[ImGuiCol_ButtonHovered] = v4(IM_COL32(38, 46, 60, 255));
    c[ImGuiCol_ButtonActive] = v4(IM_COL32(48, 58, 76, 255));
    c[ImGuiCol_Header] = v4(IM_COL32(24, 60, 96, 255));
    c[ImGuiCol_HeaderHovered] = v4(IM_COL32(30, 74, 116, 255));
    c[ImGuiCol_HeaderActive] = v4(IM_COL32(24, 60, 96, 255));
    c[ImGuiCol_Separator] = v4(kBorder);
    c[ImGuiCol_SeparatorHovered] = v4(kAccentDim);
    c[ImGuiCol_SeparatorActive] = v4(kAccent);
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered] = v4(kAccentDim);
    c[ImGuiCol_ResizeGripActive] = v4(kAccent);
    c[ImGuiCol_Tab] = v4(kPanel);
    c[ImGuiCol_TabHovered] = v4(kPanelHi);
    c[ImGuiCol_TabActive] = v4(IM_COL32(24, 60, 96, 255));
    c[ImGuiCol_PlotLines] = v4(kAccent);
    c[ImGuiCol_PlotLinesHovered] = v4(kAccentHi);
    c[ImGuiCol_PlotHistogram] = v4(kAccent);
    c[ImGuiCol_PlotHistogramHovered] = v4(kAccentHi);
    c[ImGuiCol_TextSelectedBg] = v4(IM_COL32(0, 120, 190, 120));
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
    c[ImGuiCol_DragDropTarget] = v4(kAccent);
    c[ImGuiCol_NavHighlight] = v4(kAccent);
}

}  // namespace vexora::theme
