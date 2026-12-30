// VEXORA Emulator — low-level input hook implementation.
#include "input/input_hook.h"

namespace vexora {

InputHook* InputHook::sActive_ = nullptr;

bool InputHook::install(KeyFn key, MoveFn move) {
    key_ = std::move(key);
    move_ = std::move(move);
    sActive_ = this;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    kbHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, hInst, 0);
    msHook_ = SetWindowsHookExW(WH_MOUSE_LL, mouseProc, hInst, 0);
    return kbHook_ != nullptr && msHook_ != nullptr;
}

void InputHook::uninstall() {
    if (kbHook_) {
        UnhookWindowsHookEx(kbHook_);
        kbHook_ = nullptr;
    }
    if (msHook_) {
        UnhookWindowsHookEx(msHook_);
        msHook_ = nullptr;
    }
    if (sActive_ == this) sActive_ = nullptr;
}

bool InputHook::isForegroundTarget() const {
    DWORD target = targetPid_.load();
    if (target == 0) return false;
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == target;
}

LRESULT CALLBACK InputHook::keyboardProc(int code, WPARAM w, LPARAM l) {
    if (sActive_) return sActive_->handleKey(code, w, l);
    return CallNextHookEx(nullptr, code, w, l);
}

LRESULT CALLBACK InputHook::mouseProc(int code, WPARAM w, LPARAM l) {
    if (sActive_) return sActive_->handleMouse(code, w, l);
    return CallNextHookEx(nullptr, code, w, l);
}

LRESULT InputHook::handleKey(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && active_.load()) {
        const auto* kbs = reinterpret_cast<const KBDLLHOOKSTRUCT*>(l);
        bool down = (w == WM_KEYDOWN || w == WM_SYSKEYDOWN);
        bool up = (w == WM_KEYUP || w == WM_SYSKEYUP);
        if ((down || up) && kbs && isForegroundTarget() && key_) {
            if (key_(static_cast<int>(kbs->vkCode), down)) {
                return 1;  // consumed
            }
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

LRESULT InputHook::handleMouse(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && active_.load() && isForegroundTarget()) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(l);
        if (ms) {
            if (w == WM_MOUSEMOVE && move_) {
                if (!hasLast_) {
                    lastPt_ = ms->pt;
                    hasLast_ = true;
                }
                int dx = ms->pt.x - lastPt_.x;
                int dy = ms->pt.y - lastPt_.y;
                lastPt_ = ms->pt;
                if (dx != 0 || dy != 0) move_(dx, dy);
            } else if (key_) {
                int vk = 0;
                bool down = false;
                bool isBtn = true;
                switch (w) {
                    case WM_LBUTTONDOWN: vk = VK_LBUTTON; down = true; break;
                    case WM_LBUTTONUP: vk = VK_LBUTTON; down = false; break;
                    case WM_RBUTTONDOWN: vk = VK_RBUTTON; down = true; break;
                    case WM_RBUTTONUP: vk = VK_RBUTTON; down = false; break;
                    case WM_MBUTTONDOWN: vk = VK_MBUTTON; down = true; break;
                    case WM_MBUTTONUP: vk = VK_MBUTTON; down = false; break;
                    default: isBtn = false; break;
                }
                if (isBtn && key_(vk, down)) {
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

}  // namespace vexora
