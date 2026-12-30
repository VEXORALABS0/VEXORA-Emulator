// VEXORA Emulator — low-latency multitouch injector.
// Speaks the Linux input (MT protocol B) directly via `sendevent` over a persistent
// `adb shell` pipe, giving press/hold/move/release with no per-tap adb startup cost.
#pragma once

#include <set>
#include <string>

namespace vexora {

class AdbBridge;

class TouchInjector {
public:
    void setAdb(AdbBridge* adb) { adb_ = adb; }
    void configure(int screenW, int screenH, const std::string& device, int absMaxX, int absMaxY);

    // Opens the persistent shell and auto-detects the touch device if needed.
    bool ensureReady(std::string* err = nullptr);
    void shutdown();

    // Returns a touch slot id 0..9, or -1 if unavailable / not ready.
    int press(float nx, float ny);
    void move(int id, float nx, float ny);
    void release(int id);

    void tap(float nx, float ny);
    void swipe(float nx, float ny, float nx2, float ny2);

    const std::string& device() const { return device_; }
    int absMaxX() const { return absMaxX_; }
    int absMaxY() const { return absMaxY_; }
    bool ready() const { return ready_; }

private:
    std::string detectDevice();
    void send(const std::string& line);
    int allocId();
    int toX(float nx) const;
    int toY(float ny) const;
    std::string ev(int type, int code, int value) const;

    AdbBridge* adb_ = nullptr;
    std::string device_ = "/dev/input/event1";  // fallback if auto-detect fails
    int screenW_ = 1280;
    int screenH_ = 720;
    int absMaxX_ = 32767;
    int absMaxY_ = 32767;
    bool ready_ = false;
    bool autoDetect_ = true;
    bool used_[10] = {false};
    int activeCount_ = 0;
};

}  // namespace vexora
