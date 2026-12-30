// VEXORA Emulator — application settings + JSON persistence.
#pragma once

#include <filesystem>
#include <string>

namespace vexora {

struct Settings {
    int ramMB = 1536;            // 1024..2048
    int cpuCores = 2;            // 1..2
    int width = 1280;            // 960 or 1280
    int height = 720;            // 540 or 720
    int fpsCap = 60;             // 30 or 60
    std::string renderer = "angle_dx11";
    bool whpx = true;            // Windows Hypervisor Platform, TCG fallback
    int volume = 100;            // 0..100
    std::string keymapProfile = "freefire";
    std::string appPackage = "com.dts.freefireth";
    std::string lastApk;
    std::string touchDevice;     // empty => auto-detect
    int absMaxX = 32767;
    int absMaxY = 32767;

    // Clamp/normalize all fields into the supported range.
    void sanitize();

    bool load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path) const;
};

}  // namespace vexora
