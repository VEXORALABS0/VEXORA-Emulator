// VEXORA Emulator — low-level input hook active only while the guest window is foreground.
#pragma once

#include <windows.h>
#include <atomic>
#include <functional>

namespace vexora {

class InputHook {
public:
    using KeyFn = std::function<bool(int vk, bool down)>;  // return true to suppress
    using MoveFn = std::function<void(int dx, int dy)>;

    bool install(KeyFn key, MoveFn move);
    void uninstall();

    void setActive(bool a) { active_.store(a); }
    bool active() const { return active_.load(); }
    void setTargetPid(DWORD pid) {
        targetPid_.store(pid);
        hasLast_ = false;
    }
    bool isForegroundTarget() const;

private:
    static LRESULT CALLBACK keyboardProc(int code, WPARAM w, LPARAM l);
    static LRESULT CALLBACK mouseProc(int code, WPARAM w, LPARAM l);
    LRESULT handleKey(int code, WPARAM w, LPARAM l);
    LRESULT handleMouse(int code, WPARAM w, LPARAM l);

    KeyFn key_;
    MoveFn move_;
    std::atomic<bool> active_{false};
    std::atomic<DWORD> targetPid_{0};
    HHOOK kbHook_ = nullptr;
    HHOOK msHook_ = nullptr;
    POINT lastPt_{0, 0};
    bool hasLast_ = false;

    static InputHook* sActive_;
};

}  // namespace vexora
