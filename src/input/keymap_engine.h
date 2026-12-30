// VEXORA Emulator — maps keyboard/mouse events to touch gestures via the injector.
#pragma once

#include <unordered_map>

#include "input/keymap.h"
#include "input/touch_inject.h"

namespace vexora {

class KeymapEngine {
public:
    void setProfile(const KeymapProfile& p) {
        profile_ = p;
        held_.clear();
        moveMask_ = 0;
        approachTouchId_ = -1;
        moveTouchId_ = -1;
        aimTouchId_ = -1;
        aimActive_ = false;
        aimBinding_ = nullptr;
    }
    void setInjector(TouchInjector* t) { injector_ = t; }
    const KeymapProfile& profile() const { return profile_; }

    bool isMapped(int vk) const;
    // Returns true if the key was consumed by the keymap.
    bool onKey(int vk, bool down);
    void onMouseMove(int dx, int dy);
    // Release every held touch (call on engine stop / focus loss).
    void reset();

private:
    const KeyBinding* bindingForVk(int vk) const;
    const KeyBinding* anyMoveBinding() const;
    void updateMoveStick();
    void releaseAllTouches();

    KeymapProfile profile_;
    TouchInjector* injector_ = nullptr;
    std::unordered_map<int, int> held_;  // vk -> touch id (Hold bindings)
    unsigned moveMask_ = 0;              // bit0 up, bit1 down, bit2 left, bit3 right
    int moveTouchId_ = -1;
    float moveDx_ = 0.0f;
    float moveDy_ = 0.0f;
    bool aimActive_ = false;
    const KeyBinding* aimBinding_ = nullptr;
    int aimTouchId_ = -1;
    float aimX_ = 0.0f;
    float aimY_ = 0.0f;
    float aimSentX_ = 0.0f;
    float aimSentY_ = 0.0f;
    int approachTouchId_ = -1;
};

}  // namespace vexora
