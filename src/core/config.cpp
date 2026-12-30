// VEXORA Emulator — settings implementation.
#include "core/config.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>

using json = nlohmann::json;

namespace vexora {

void Settings::sanitize() {
    ramMB = std::clamp(ramMB, 1024, 2048);
    cpuCores = std::clamp(cpuCores, 1, 2);
    // Resolution presets only.
    if (!((width == 960 && height == 540) || (width == 1280 && height == 720))) {
        width = 1280;
        height = 720;
    }
    if (fpsCap != 30 && fpsCap != 60) fpsCap = 60;
    if (renderer != "angle_dx11" && renderer != "angle_dx9") renderer = "angle_dx11";
    volume = std::clamp(volume, 0, 100);
    if (absMaxX <= 0) absMaxX = 32767;
    if (absMaxY <= 0) absMaxY = 32767;
    if (keymapProfile.empty()) keymapProfile = "freefire";
    if (appPackage.empty()) appPackage = "com.dts.freefireth";
}

bool Settings::load(const std::filesystem::path& path) {
    std::ifstream f(path);
    if (!f) return false;
    json j;
    try {
        f >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object()) return false;

    auto getInt = [&](const char* key, int fallback) -> int {
        auto it = j.find(key);
        if (it != j.end() && it->is_number_integer()) return it->get<int>();
        return fallback;
    };
    auto getStr = [&](const char* key, const std::string& fallback) -> std::string {
        auto it = j.find(key);
        if (it != j.end() && it->is_string()) return it->get<std::string>();
        return fallback;
    };
    auto getBool = [&](const char* key, bool fallback) -> bool {
        auto it = j.find(key);
        if (it != j.end() && it->is_boolean()) return it->get<bool>();
        return fallback;
    };

    ramMB = getInt("ramMB", ramMB);
    cpuCores = getInt("cpuCores", cpuCores);
    width = getInt("width", width);
    height = getInt("height", height);
    fpsCap = getInt("fpsCap", fpsCap);
    renderer = getStr("renderer", renderer);
    whpx = getBool("whpx", whpx);
    volume = getInt("volume", volume);
    keymapProfile = getStr("keymapProfile", keymapProfile);
    appPackage = getStr("appPackage", appPackage);
    lastApk = getStr("lastApk", lastApk);
    touchDevice = getStr("touchDevice", touchDevice);
    absMaxX = getInt("absMaxX", absMaxX);
    absMaxY = getInt("absMaxY", absMaxY);

    sanitize();
    return true;
}

bool Settings::save(const std::filesystem::path& path) const {
    json j = {
        {"ramMB", ramMB},
        {"cpuCores", cpuCores},
        {"width", width},
        {"height", height},
        {"fpsCap", fpsCap},
        {"renderer", renderer},
        {"whpx", whpx},
        {"volume", volume},
        {"keymapProfile", keymapProfile},
        {"appPackage", appPackage},
        {"lastApk", lastApk},
        {"touchDevice", touchDevice},
        {"absMaxX", absMaxX},
        {"absMaxY", absMaxY},
    };
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path);
    if (!f) return false;
    f << j.dump(2) << "\n";
    return static_cast<bool>(f);
}

}  // namespace vexora
