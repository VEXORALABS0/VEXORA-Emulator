// VEXORA Emulator - entry point.
#include "app.h"
#include "main_window.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  vx::App app;
  app.instance = instance;
  return vx::RunMainWindow(instance, app);
}
