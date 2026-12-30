// VEXORA Emulator — frontend application (Win32 + DirectX 11 + Dear ImGui).
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <imgui.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "core/async.h"
#include "core/config.h"
#include "engine/adb_bridge.h"
#include "engine/qemu_launcher.h"
#include "engine/vm_config.h"
#include "input/input_hook.h"
#include "input/keymap.h"
#include "input/keymap_engine.h"
#include "input/raw_input.h"
#include "input/touch_inject.h"

namespace vexora {

enum class Screen { Home, ApkInstaller, Keymap };
enum class StatusKind { Info, Ok, Warn, Error };

class App {
public:
    int run(HINSTANCE hInst, int nCmdShow);

private:
    // ---- window / device ----
    HWND hwnd_ = nullptr;
    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    IDXGISwapChain* swapChain_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;
    UINT resizeWidth_ = 0;
    UINT resizeHeight_ = 0;
    bool resizing_ = false;
    bool done_ = false;
    bool fullscreen_ = false;
    WINDOWPLACEMENT prevPlacement_{};

    ImFont* fontBody_ = nullptr;
    ImFont* fontSmall_ = nullptr;
    ImFont* fontBold_ = nullptr;
    ImFont* fontTitle_ = nullptr;
    float scale_ = 1.0f;  // DPI scale (96 DPI = 1.0)

    bool createWindow(HINSTANCE hInst, int nCmdShow);
    bool createDeviceD3D();
    void cleanupDeviceD3D();
    void createRenderTarget();
    void cleanupRenderTarget();
    void createImGui();
    void destroyImGui();
    void mainLoop();
    void renderFrame();
    void toggleFullscreen();

    static LRESULT CALLBACK sWndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT wndProc(HWND, UINT, WPARAM, LPARAM);

    // ---- state ----
    Screen screen_ = Screen::Home;
    Settings settings_;
    ImageManifest manifest_;

    QemuLauncher qemu_;
    AdbBridge adb_;
    TouchInjector touch_;
    KeymapProfile keymap_;
    KeymapEngine keymapEngine_;
    RawInput rawInput_;
    InputHook inputHook_;

    TaskPtr bootTask_;
    TaskPtr installTask_;
    TaskPtr shotTask_;
    TaskPtr statusTask_;
    TaskPtr auxTask_;
    uint64_t nextStatusPoll_ = 0;
    std::atomic<bool> adbOnline_{false};
    std::atomic<bool> touchReady_{false};
    std::atomic<bool> shuttingDown_{false};
    bool engineWasRunning_ = false;
    bool whpxAvailable_ = false;
    char appPackageBuf_[128] = {};
    std::mutex adbMutex_;                 // serializes adb_ across UI + worker tasks
    Settings settingsBackup_{};           // snapshot while the settings modal is open
    bool keymapEnabled_ = true;
    bool profileDirty_ = false;
    bool draggingEnd_ = false;

    StatusKind statusKind_ = StatusKind::Info;
    std::string statusText_ = "Ready.";

    std::string selectedApk_;
    std::vector<std::string> pendingDrops_;
    std::string installLog_;
    int captureStartFrame_ = 0;
    bool requestSettingsOpen_ = false;

    int selectedBinding_ = -1;
    int draggingBinding_ = -1;
    bool capturingKey_ = false;

    bool showSettingsModal_ = false;
    bool showVolumePopup_ = false;
    int volumeEdit_ = 100;

    // ---- helpers ----
    void setStatus(const std::string& msg, StatusKind kind = StatusKind::Info);
    void pollTasks();
    bool engineRunning();

    VmConfig buildVmConfig() const;
    void launchEngine();
    void stopEngine(bool force);
    void restartEngine();
    void takeScreenshot();
    void installApk(const std::string& path);
    void applyVolume(int volume);
    void onRawEvent(const RawEvent& ev);
    void handleDroppedFiles(HDROP drop);
    void onEngineExited();
    void loadKeymap();
    void saveKeymap();
    KeymapProfile makeDefaultFreeFire() const;
    void launchAppPackage();

    // ---- UI ----
    void renderTitleBar();
    void renderSidebar();
    void renderContent();
    void renderHome();
    void renderApkInstaller();
    void renderKeymapEditor();
    void renderStatusBar();
    void renderModals();
    void renderSettingsModal();
    void renderVolumePopup();
    void renderKeymapCanvas(ImVec2 avail);
    void renderUI();
};

}  // namespace vexora
