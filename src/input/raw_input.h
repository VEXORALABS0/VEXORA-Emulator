// VEXORA Emulator — Windows Raw Input registration for the frontend window.
#pragma once

#include <windows.h>
#include <functional>

namespace vexora {

enum class RawEventType { KeyDown, KeyUp, MouseMove, MouseButtonDown, MouseButtonUp };

struct RawEvent {
    RawEventType type = RawEventType::KeyDown;
    int vk = 0;
    int dx = 0;
    int dy = 0;
};

class RawInput {
public:
    using Callback = std::function<void(const RawEvent&)>;

    bool registerWindow(HWND hwnd, Callback cb);
    void unregisterWindow();
    // Call from WM_INPUT; returns true if an event was decoded.
    bool process(LPARAM lParam);

private:
    Callback cb_;
    bool registered_ = false;
};

}  // namespace vexora
