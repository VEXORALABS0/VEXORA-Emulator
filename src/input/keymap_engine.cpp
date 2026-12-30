// VEXORA Emulator — keymap engine implementation.
#include "input/keymap_engine.h"

#include <algorithm>
#include <cmath>

namespace vexora {

namespace {
constexpr unsigned kMaskUp = 1u << 0;
constexpr unsigned kMaskDown = 1u << 1;
constexpr unsigned kMaskLeft = 1u << 2;
constexpr unsigned kMaskRight = 1u << 3;

bool isMoveType(BindingType t) {
    return t == BindingType::MoveUp || t == BindingType::MoveDown || t == BindingType::MoveLeft ||
           t == BindingType::MoveRight;
}
}  // namespace

const KeyBinding* KeymapEngine::bindingForVk(int vk) const {
    std::string name = vkToKeyName(vk);
    if (name.empty()) return nullptr;
    const KeyBinding* b = profile_.find(name);
    if (b && b->enabled) return b;
    return nullptr;
}

bool KeymapEngine::isMapped(int vk) const {
    return bindingForVk(vk) != nullptr;
}

const KeyBinding* KeymapEngine::anyMoveBinding() const {
    for (const auto& b : profile_.bindings) {
        if (b.enabled && isMoveType(b.type)) return &b;
    }
    return nullptr;
}

// WASD / arrow keys drive one virtual touch slot anchored at the joystick centre from the
// move_* bindings. The slot travels +/- radius (normalized) in the pressed direction.
void KeymapEngine::updateMoveStick() {
    if (!injector_) return;
    float dx = 0.0f, dy = 0.0f;
    if (moveMask_ & kMaskRight) dx += 1.0f;
    if (moveMask_ & kMaskLeft) dx -= 1.0f;
    if (moveMask_ & kMaskDown) dy += 1.0f;
    if (moveMask_ & kMaskUp) dy -= 1.0f;

    if (dx == 0.0f && dy == 0.0f) {
        if (moveTouchId_ >= 0) {
            injector_->release(moveTouchId_);
            moveTouchId_ = -1;
        }
        moveDx_ = moveDy_ = 0.0f;
        return;
    }

    const KeyBinding* base = anyMoveBinding();
    if (!base) return;
    const float len = std::sqrt(dx * dx + dy * dy);
    dx /= len;
    dy /= len;

    const float travel = std::clamp(base->radius, 0.02f, 0.25f);
    const float nx = std::clamp(base->x + dx * travel * 0.72f, 0.02f, 0.98f);
    const float ny = std::clamp(base->y + dy * travel * 0.72f, 0.02f, 0.98f);
    if (std::fabs(nx - moveDx_) < 0.001f && std::fabs(ny - moveDy_) < 0.001f && moveTouchId_ >= 0) {
        return;
    }
    moveDx_ = nx;
    moveDy_ = ny;

    if (moveTouchId_ < 0) {
        moveTouchId_ = injector_->press(nx, ny);
    } else {
        injector_->move(moveTouchId_, nx, ny);
    }
}

bool KeymapEngine::onKey(int vk, bool down) {
    const KeyBinding* b = bindingForVk(vk);
    if (!b || !injector_) return false;

    switch (b->type) {
        case BindingType::Tap:
            if (down) injector_->tap(b->x, b->y);
            return true;

        case BindingType::Swipe:
            if (down) injector_->swipe(b->x, b->y, b->x2, b->y2);
            return true;

        case BindingType::Aim:
            if (down) {
                if (!aimActive_) {
                    aimActive_ = true;
                    aimBinding_ = b;
                    aimX_ = aimSentX_ = b->x;
                    aimY_ = aimSentY_ = b->y;
                    aimTouchId_ = injector_->press(b->x, b->y);
                }
            } else {
                if (aimTouchId_ >= 0) {
                    injector_->release(aimTouchId_);
                    aimTouchId_ = -1;
                }
                aimActive_ = false;
                aimBinding_ = nullptr;
            }
            return true;

        case BindingType::MoveUp:
        case BindingType::MoveDown:
        case BindingType::MoveLeft:
        case BindingType::MoveRight: {
            unsigned bit = 0;
            if (b->type == BindingType::MoveUp) bit = kMaskUp;
            else if (b->type == BindingType::MoveDown) bit = kMaskDown;
            else if (b->type == BindingType::MoveLeft) bit = kMaskLeft;
            else bit = kMaskRight;
            if (down) moveMask_ |= bit;
            else moveMask_ &= ~bit;
            updateMoveStick();
            return true;
        }

        case BindingType::Hold: {
            if (down) {
                if (held_.find(vk) == held_.end()) {
                    int id = injector_->press(b->x, b->y);
                    if (id >= 0) held_[vk] = id;
                }
            } else {
                auto it = held_.find(vk);
                if (it != held_.end()) {
                    injector_->release(it->second);
                    held_.erase(it);
                }
            }
            return true;
        }
    }
    return false;
}

// While the Aim key is held, mouse deltas drag a persistent touch slot around the
// anchor point defined by the Aim binding. Recentres when the slot reaches its box edge.
void KeymapEngine::onMouseMove(int dx, int dy) {
    if (!aimActive_ || !aimBinding_ || !injector_ || aimTouchId_ < 0) return;
    if (dx == 0 && dy == 0) return;

    const float sens = std::clamp(aimBinding_->sensitivity, 0.1f, 5.0f) * 0.0014f;
    aimX_ += static_cast<float>(dx) * sens;
    aimY_ += static_cast<float>(dy) * sens;

    const float ax = aimBinding_->x;
    const float ay = aimBinding_->y;
    const float halfX = 0.16f;
    const float halfY = 0.12f;
    const float minX = std::max(0.02f, ax - halfX);
    const float maxX = std::min(0.98f, ax + halfX);
    const float minY = std::max(0.02f, ay - halfY);
    const float maxY = std::min(0.98f, ay + halfY);

    if (aimX_ < minX || aimX_ > maxX || aimY_ < minY || aimY_ > maxY) {
        // Recentre: lift and redeposit the touch slot at the anchor so the gesture can continue.
        injector_->release(aimTouchId_);
        aimX_ = aimSentX_ = ax;
        aimY_ = aimSentY_ = ay;
        aimTouchId_ = injector_->press(ax, ay);
        return;
    }

    // Quantize small movements so a 1000 Hz mouse does not flood the adb shell pipe.
    if (std::fabs(aimX_ - aimSentX_) < 0.0012f && std::fabs(aimY_ - aimSentY_) < 0.0012f) return;
    aimSentX_ = aimX_;
    aimSentY_ = aimY_;
    injector_->move(aimTouchId_, aimX_, aimY_);
}

void KeymapEngine::releaseAllTouches() {
    if (injector_) {
        for (auto& kv : held_) injector_->release(kv.second);
        if (moveTouchId_ >= 0) injector_->release(moveTouchId_);
        if (aimTouchId_ >= 0) injector_->release(aimTouchId_);
        if (approachTouchId_ >= 0) injector_->release(approachTouchId_);
    }
    held_.clear();
    moveTouchId_ = -1;
    aimTouchId_ = -1;
    approachTouchId_ = -1;
    moveMask_ = 0;
    moveDx_ = moveDy_ = 0.0f;
    aimActive_ = false;
    aimBinding_ = nullptr;
}

void KeymapEngine::reset() {
    releaseAllTouches();
}

}  // namespace vexora
