// VEXORA Emulator — multitouch injector implementation.
#include "input/touch_inject.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "core/logger.h"
#include "engine/adb_bridge.h"

namespace vexora {

namespace {
// Linux input event constants (linux/input-event-codes.h).
constexpr int EV_SYN = 0;
constexpr int EV_KEY = 1;
constexpr int EV_ABS = 3;
constexpr int SYN_REPORT = 0;
constexpr int BTN_TOUCH = 0x14A;         // 330
constexpr int ABS_MT_SLOT = 0x2F;        // 47
constexpr int ABS_MT_POSITION_X = 0x35;  // 53
constexpr int ABS_MT_POSITION_Y = 0x36;  // 54
constexpr int ABS_MT_TRACKING_ID = 0x39; // 57
}  // namespace

void TouchInjector::configure(int screenW, int screenH, const std::string& device, int absMaxX, int absMaxY) {
    screenW_ = screenW;
    screenH_ = screenH;
    if (!device.empty()) {
        device_ = device;
        autoDetect_ = false;
    } else {
        autoDetect_ = true;
    }
    if (absMaxX > 0) absMaxX_ = absMaxX;
    if (absMaxY > 0) absMaxY_ = absMaxY;
}

int TouchInjector::toX(float nx) const {
    nx = std::clamp(nx, 0.0f, 1.0f);
    return static_cast<int>(nx * static_cast<float>(absMaxX_));
}

int TouchInjector::toY(float ny) const {
    ny = std::clamp(ny, 0.0f, 1.0f);
    return static_cast<int>(ny * static_cast<float>(absMaxY_));
}

std::string TouchInjector::ev(int type, int code, int value) const {
    return "sendevent " + device_ + " " + std::to_string(type) + " " + std::to_string(code) + " " +
           std::to_string(value);
}

void TouchInjector::send(const std::string& line) {
    if (adb_ && adb_->hasInputShell()) {
        adb_->writeToInputShell(line);
    }
}

std::string TouchInjector::detectDevice() {
    if (!adb_) return device_;
    std::string out = adb_->shell("getevent -pl");
    if (out.empty()) return device_;

    std::string curDev;
    std::string chosen;
    bool blockTouch = false;
    bool blockAbs = false;
    int foundMaxX = absMaxX_;
    int foundMaxY = absMaxY_;

    auto finalizeBlock = [&]() {
        if (chosen.empty() && !curDev.empty() && blockTouch && blockAbs) {
            chosen = curDev;
        }
    };

    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.rfind("add device", 0) == 0) {
            finalizeBlock();
            auto slash = line.find('/');
            curDev = (slash != std::string::npos) ? line.substr(slash) : std::string();
            blockTouch = false;
            blockAbs = false;
            continue;
        }
        if (line.find("BTN_TOUCH") != std::string::npos) blockTouch = true;
        if (line.find("ABS_MT_POSITION_X") != std::string::npos || line.find("ABS_X") != std::string::npos) {
            blockAbs = true;
            auto mp = line.find("max ");
            if (mp != std::string::npos) {
                int v = std::atoi(line.c_str() + mp + 4);
                if (v > 0) foundMaxX = std::min(v, foundMaxX);
            }
        }
        if (line.find("ABS_MT_POSITION_Y") != std::string::npos || line.find("ABS_Y") != std::string::npos) {
            auto mp = line.find("max ");
            if (mp != std::string::npos) {
                int v = std::atoi(line.c_str() + mp + 4);
                if (v > 0) foundMaxY = std::min(v, foundMaxY);
            }
        }
    }
    finalizeBlock();

    if (!chosen.empty()) {
        device_ = chosen;
        absMaxX_ = foundMaxX;
        absMaxY_ = foundMaxY;
        logInfo("touch device auto-detected: %s (%dx%d)", device_.c_str(), absMaxX_, absMaxY_);
    } else {
        logWarn("touch device auto-detect failed; falling back to %s", device_.c_str());
    }
    return device_;
}

bool TouchInjector::ensureReady(std::string* err) {
    if (!adb_) {
        if (err) *err = "adb bridge not attached";
        return false;
    }
    if (!adb_->openInputShell()) {
        if (err) *err = "failed to open adb input shell";
        return false;
    }
    if (autoDetect_ || device_.empty()) {
        detectDevice();
        autoDetect_ = false;
    }
    ready_ = true;
    return true;
}

void TouchInjector::shutdown() {
    if (adb_) adb_->closeInputShell();
    ready_ = false;
}

int TouchInjector::allocId() {
    for (int i = 0; i < 10; ++i) {
        if (!used_[i]) {
            used_[i] = true;
            return i;
        }
    }
    return -1;
}

int TouchInjector::press(float nx, float ny) {
    if (!ready_) return -1;
    int id = allocId();
    if (id < 0) return -1;

    int x = toX(nx), y = toY(ny);
    bool first = (activeCount_ == 0);

    std::string s;
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, id + 1) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_X, x) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_Y, y) + ";";
    if (first) s += ev(EV_KEY, BTN_TOUCH, 1) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0);
    send(s);
    ++activeCount_;
    return id;
}

void TouchInjector::move(int id, float nx, float ny) {
    if (!ready_ || id < 0 || id >= 10 || !used_[id]) return;
    int x = toX(nx), y = toY(ny);
    std::string s;
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_X, x) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_Y, y) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0);
    send(s);
}

void TouchInjector::release(int id) {
    if (id < 0 || id >= 10 || !used_[id]) return;
    used_[id] = false;
    if (activeCount_ > 0) --activeCount_;
    bool last = (activeCount_ == 0);

    std::string s;
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, -1) + ";";
    if (last) s += ev(EV_KEY, BTN_TOUCH, 0) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0);
    send(s);
}

void TouchInjector::tap(float nx, float ny) {
    if (!ready_) return;
    int id = allocId();
    if (id < 0) return;
    int x = toX(nx), y = toY(ny);
    bool first = (activeCount_ == 0);

    std::string s;
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, id + 1) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_X, x) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_Y, y) + ";";
    if (first) s += ev(EV_KEY, BTN_TOUCH, 1) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0) + ";";
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, -1) + ";";
    if (first) s += ev(EV_KEY, BTN_TOUCH, 0) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0);
    send(s);
    used_[id] = false;
}

void TouchInjector::swipe(float nx, float ny, float nx2, float ny2) {
    if (!ready_) return;
    int id = allocId();
    if (id < 0) return;
    int x1 = toX(nx), y1 = toY(ny);
    int x2 = toX(nx2), y2 = toY(ny2);
    bool first = (activeCount_ == 0);

    std::string s;
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, id + 1) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_X, x1) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_Y, y1) + ";";
    if (first) s += ev(EV_KEY, BTN_TOUCH, 1) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0) + ";";
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_X, x2) + ";";
    s += ev(EV_ABS, ABS_MT_POSITION_Y, y2) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0) + ";";
    s += ev(EV_ABS, ABS_MT_SLOT, id) + ";";
    s += ev(EV_ABS, ABS_MT_TRACKING_ID, -1) + ";";
    if (first) s += ev(EV_KEY, BTN_TOUCH, 0) + ";";
    s += ev(EV_SYN, SYN_REPORT, 0);
    send(s);
    used_[id] = false;
}

}  // namespace vexora
