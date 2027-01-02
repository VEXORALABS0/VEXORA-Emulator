// VEXORA Emulator - entry point.
#include "app.h"
#include "main_window.h"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  // Single-instance guard: if another VEXORA is already running, bring it
  // forward and exit this process immediately.
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Global\\VEXORA_EMULATOR_SINGLE_INSTANCE");
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    if (mutex) CloseHandle(mutex);
    HWND existing = FindWindowW(L"VexoraMainWindow", nullptr);
    if (existing) {
      ShowWindow(existing, SW_RESTORE);
      SetForegroundWindow(existing);
    }
    return 0;
  }

  vx::App app;
  app.instance = instance;
  int rc = vx::RunMainWindow(instance, app);

  if (mutex) {
    ReleaseMutex(mutex);
    CloseHandle(mutex);
  }
  return rc;
}