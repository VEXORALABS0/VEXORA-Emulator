// VEXORA Emulator — ADB bridge (device state, APK install, screenshot, input shell).
#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace vexora {

class AdbBridge {
public:
    void setAdbPath(const std::string& path) { adbPath_ = path; }
    const std::string& adbPath() const { return adbPath_; }
    void setSerial(const std::string& serial) { serial_ = serial; }
    const std::string& serial() const { return serial_; }

    // Connect to the forwarded guest ADB port (127.0.0.1:<port>).
    bool connect(int port, std::string* out = nullptr);
    bool isDeviceOnline();
    // `adb root` restarts adbd as root so sendevent/input inject works on userdebug images.
    // Returns true if the daemon is (now) running as root; reconnects the device afterwards.
    bool enableRoot(std::string* out = nullptr);

    bool installApk(const std::string& apkPath, std::string& outLog);
    bool startApp(const std::string& package);
    bool forceStop(const std::string& package);
    bool screenshot(const std::string& outPng);
    bool keyEvent(int keyCode);
    std::string shell(const std::string& cmd);

    // Persistent `adb shell` used by TouchInjector for fast, batched input.
    bool openInputShell();
    void closeInputShell();
    bool writeToInputShell(const std::string& cmd);
    bool hasInputShell() const { return shellProc_ != nullptr && shellStdin_ != nullptr; }

private:
    bool runAdb(const std::vector<std::string>& args, std::string& out, int* exitCode = nullptr);
    bool spawnPersistent(const std::vector<std::string>& args);

    std::string adbPath_;
    std::string serial_;

    PROCESS_INFORMATION shellProc_{};
    HANDLE shellStdin_ = nullptr;
};

}  // namespace vexora
