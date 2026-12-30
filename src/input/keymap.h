// VEXORA Emulator — keymap profile model (bindings mapped to normalized screen points).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace vexora {

enum class BindingType {
    Tap,        // single tap at (x,y)
    Hold,       // press and hold at (x,y)
    Swipe,      // swipe (x,y) -> (x2,y2)
    Aim,        // mouse-look pivot at (x,y); enables relative look while held
    MoveUp,     // joystick-zone hold
    MoveDown,
    MoveLeft,
    MoveRight,
};

struct KeyBinding {
    std::string key;                  // "W", "RightMouse", "Space", ...
    BindingType type = BindingType::Tap;
    float x = 0.5f;                   // normalized 0..1 screen coordinates
    float y = 0.5f;
    float x2 = 0.5f;                  // swipe end
    float y2 = 0.5f;
    float radius = 0.04f;             // editor marker size (normalized)
    float sensitivity = 1.0f;         // aim sensitivity
    bool enabled = true;
};

struct KeymapProfile {
    std::string name = "default";
    int screenWidth = 1280;
    int screenHeight = 720;
    std::string touchDevice;          // empty => auto-detect on connect
    std::vector<KeyBinding> bindings;

    static KeymapProfile load(const std::filesystem::path& path, bool* ok = nullptr);
    bool save(const std::filesystem::path& path) const;

    const KeyBinding* find(const std::string& key) const;
    KeyBinding* findMut(const std::string& key);
};

const char* bindingTypeName(BindingType t);
BindingType bindingTypeFromName(const std::string& s);

// Virtual-key <-> canonical binding key name helpers.
int keyNameToVk(const std::string& name);   // returns 0 if unknown
std::string vkToKeyName(int vk);            // returns "" if unknown

}  // namespace vexora
