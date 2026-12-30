// VEXORA Emulator — keymap implementation.
#include "input/keymap.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_map>

using json = nlohmann::json;

namespace vexora {

const char* bindingTypeName(BindingType t) {
    switch (t) {
        case BindingType::Tap: return "tap";
        case BindingType::Hold: return "hold";
        case BindingType::Swipe: return "swipe";
        case BindingType::Aim: return "aim";
        case BindingType::MoveUp: return "move_up";
        case BindingType::MoveDown: return "move_down";
        case BindingType::MoveLeft: return "move_left";
        case BindingType::MoveRight: return "move_right";
    }
    return "tap";
}

BindingType bindingTypeFromName(const std::string& s) {
    if (s == "hold") return BindingType::Hold;
    if (s == "swipe") return BindingType::Swipe;
    if (s == "aim") return BindingType::Aim;
    if (s == "move_up") return BindingType::MoveUp;
    if (s == "move_down") return BindingType::MoveDown;
    if (s == "move_left") return BindingType::MoveLeft;
    if (s == "move_right") return BindingType::MoveRight;
    return BindingType::Tap;
}

KeymapProfile KeymapProfile::load(const std::filesystem::path& path, bool* ok) {
    KeymapProfile p;
    if (ok) *ok = false;
    std::ifstream f(path);
    if (!f) return p;
    json j;
    try {
        f >> j;
    } catch (...) {
        return p;
    }
    if (!j.is_object()) return p;

    auto str = [&](const char* k, const std::string& d) {
        auto it = j.find(k);
        return (it != j.end() && it->is_string()) ? it->get<std::string>() : d;
    };
    auto integer = [&](const char* k, int d) {
        auto it = j.find(k);
        return (it != j.end() && it->is_number_integer()) ? it->get<int>() : d;
    };

    p.name = str("name", p.name);
    p.screenWidth = integer("screenWidth", p.screenWidth);
    p.screenHeight = integer("screenHeight", p.screenHeight);
    p.touchDevice = str("touchDevice", p.touchDevice);

    if (auto it = j.find("bindings"); it != j.end() && it->is_array()) {
        for (const auto& b : *it) {
            if (!b.is_object()) continue;
            KeyBinding kb;
            kb.key = b.value("key", std::string());
            if (kb.key.empty()) continue;
            kb.type = bindingTypeFromName(b.value("type", std::string("tap")));
            kb.x = b.value("x", 0.5f);
            kb.y = b.value("y", 0.5f);
            kb.x2 = b.value("x2", kb.x);
            kb.y2 = b.value("y2", kb.y);
            kb.radius = b.value("radius", 0.04f);
            kb.sensitivity = b.value("sensitivity", 1.0f);
            kb.enabled = b.value("enabled", true);
            p.bindings.push_back(kb);
        }
    }
    if (ok) *ok = true;
    return p;
}

bool KeymapProfile::save(const std::filesystem::path& path) const {
    json j;
    j["name"] = name;
    j["screenWidth"] = screenWidth;
    j["screenHeight"] = screenHeight;
    j["touchDevice"] = touchDevice;
    json arr = json::array();
    for (const auto& b : bindings) {
        json o;
        o["key"] = b.key;
        o["type"] = bindingTypeName(b.type);
        o["x"] = b.x;
        o["y"] = b.y;
        o["x2"] = b.x2;
        o["y2"] = b.y2;
        o["radius"] = b.radius;
        o["sensitivity"] = b.sensitivity;
        o["enabled"] = b.enabled;
        arr.push_back(o);
    }
    j["bindings"] = arr;

    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path);
    if (!f) return false;
    f << j.dump(2) << "\n";
    return static_cast<bool>(f);
}

const KeyBinding* KeymapProfile::find(const std::string& key) const {
    for (const auto& b : bindings) {
        if (b.key == key) return &b;
    }
    return nullptr;
}

KeyBinding* KeymapProfile::findMut(const std::string& key) {
    for (auto& b : bindings) {
        if (b.key == key) return &b;
    }
    return nullptr;
}

namespace {

const std::unordered_map<std::string, int>& namedKeys() {
    static const std::unordered_map<std::string, int> m = {
        {"LeftMouse", 0x01}, {"RightMouse", 0x02}, {"MiddleMouse", 0x04},
        {"Backspace", 0x08}, {"Tab", 0x09},        {"Enter", 0x0D},
        {"Shift", 0x10},     {"Ctrl", 0x11},       {"Alt", 0x12},
        {"Pause", 0x13},     {"CapsLock", 0x14},   {"Esc", 0x1B},
        {"Space", 0x20},     {"PageUp", 0x21},     {"PageDown", 0x22},
        {"End", 0x23},       {"Home", 0x24},       {"Left", 0x25},
        {"Up", 0x26},        {"Right", 0x27},      {"Down", 0x28},
        {"Insert", 0x2D},    {"Delete", 0x2E},
        {"F1", 0x70},  {"F2", 0x71},  {"F3", 0x72},  {"F4", 0x73},
        {"F5", 0x74},  {"F6", 0x75},  {"F7", 0x76},  {"F8", 0x77},
        {"F9", 0x78},  {"F10", 0x79}, {"F11", 0x7A}, {"F12", 0x7B},
    };
    return m;
}

}  // namespace

int keyNameToVk(const std::string& name) {
    if (name.size() == 1) {
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        if (c >= 'A' && c <= 'Z') return c;
        if (c >= '0' && c <= '9') return c;
    }
    auto& m = namedKeys();
    auto it = m.find(name);
    if (it != m.end()) return it->second;
    return 0;
}

std::string vkToKeyName(int vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    static const std::unordered_map<int, std::string> inv = [] {
        std::unordered_map<int, std::string> r;
        for (const auto& kv : namedKeys()) r[kv.second] = kv.first;
        return r;
    }();
    auto it = inv.find(vk);
    if (it != inv.end()) return it->second;
    return {};
}

}  // namespace vexora
