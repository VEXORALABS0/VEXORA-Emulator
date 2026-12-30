// VEXORA Emulator — Raw Input implementation.
#include "input/raw_input.h"

#include <vector>

namespace vexora {

bool RawInput::registerWindow(HWND hwnd, Callback cb) {
    cb_ = std::move(cb);
    RAWINPUTDEVICE rid[2]{};
    rid[0].usUsagePage = 0x01;
    rid[0].usUsage = 0x06;  // keyboard
    rid[0].dwFlags = RIDEV_INPUTSINK;
    rid[0].hwndTarget = hwnd;
    rid[1].usUsagePage = 0x01;
    rid[1].usUsage = 0x02;  // mouse
    rid[1].dwFlags = RIDEV_INPUTSINK;
    rid[1].hwndTarget = hwnd;
    registered_ = RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE)) == TRUE;
    return registered_;
}

void RawInput::unregisterWindow() {
    if (!registered_) return;
    RAWINPUTDEVICE rid[2]{};
    rid[0].usUsagePage = 0x01;
    rid[0].usUsage = 0x06;
    rid[0].dwFlags = RIDEV_REMOVE;
    rid[1].usUsagePage = 0x01;
    rid[1].usUsage = 0x02;
    rid[1].dwFlags = RIDEV_REMOVE;
    RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE));
    registered_ = false;
}

bool RawInput::process(LPARAM lParam) {
    UINT size = 0;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0) {
        return false;
    }
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buf.data(), &size, sizeof(RAWINPUTHEADER)) != size) {
        return false;
    }
    const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buf.data());

    if (ri->header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& kb = ri->data.keyboard;
        if (kb.VKey == 0 || kb.VKey == 0xFF) return false;
        RawEvent e;
        e.type = (kb.Flags & RI_KEY_BREAK) ? RawEventType::KeyUp : RawEventType::KeyDown;
        e.vk = kb.VKey;
        if (cb_) cb_(e);
        return true;
    }

    if (ri->header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE& ms = ri->data.mouse;
        bool emitted = false;
        if (!(ms.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            if (ms.lLastX != 0 || ms.lLastY != 0) {
                RawEvent e;
                e.type = RawEventType::MouseMove;
                e.dx = ms.lLastX;
                e.dy = ms.lLastY;
                if (cb_) cb_(e);
                emitted = true;
            }
        }
        USHORT f = ms.usButtonFlags;
        auto emit = [&](USHORT downFlag, USHORT upFlag, int vk) {
            if (f & downFlag) {
                RawEvent e;
                e.type = RawEventType::MouseButtonDown;
                e.vk = vk;
                if (cb_) cb_(e);
                emitted = true;
            }
            if (f & upFlag) {
                RawEvent e;
                e.type = RawEventType::MouseButtonUp;
                e.vk = vk;
                if (cb_) cb_(e);
                emitted = true;
            }
        };
        emit(RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP, VK_LBUTTON);
        emit(RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP, VK_RBUTTON);
        emit(RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, VK_MBUTTON);
        return emitted;
    }
    return false;
}

}  // namespace vexora
