// VEXORA Emulator - UI panel entry points (sidebar.cpp / overlay_ui.cpp).
#pragma once
#include "app.h"

namespace vx::ui {

void DrawTopBar(App& app);
void DrawSidebar(App& app);
void DrawStatusBar(App& app);
void DrawLogDrawer(App& app);
void DrawSettingsModal(App& app);
void DrawKeymapOverlay(App& app);

}  // namespace vx::ui
