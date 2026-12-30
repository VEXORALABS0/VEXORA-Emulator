// VEXORA Emulator — VM launch configuration + image manifest.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vexora {

// Everything the QEMU launcher needs for one boot. Built by the UI from Settings
// plus the guest image manifest.
struct VmConfig {
    std::string qemuExe;
    std::string kernel;
    std::string initrd;
    std::string systemImg;
    std::string userdataImg;             // writable data disk (created sparse if absent)
    std::string systemFormat = "raw";
    std::string append;                  // kernel command line
    std::string cpuModel = "qemu64,+ssse3,+sse4.1,+sse4.2";
    std::string gpu = "virtio-vga-gl";
    std::string display = "sdl,gl=on";   // host display backend (QEMU SDL with GL)
    std::string renderer = "angle_dx11";  // angle_dx11 | angle_dx9
    int ramMB = 1536;
    int cpuCores = 2;
    int width = 1280;
    int height = 720;
    int fpsCap = 60;
    int adbPort = 5555;
    bool whpx = true;
    bool headless = false;
    std::string workDir;
    std::vector<std::string> extraArgs;
};

// android-image/manifest.json — describes the debloated guest image and boot args.
struct ImageManifest {
    std::string name = "vexora-android71-x86";
    std::string version = "1.0.0";
    std::string kernel = "kernel";
    std::string initrd = "initrd.img";
    std::string systemImg = "system.img";
    std::string systemFormat = "raw";
    std::string append =
        "root=/dev/vda rw androidboot.hardware=vexora androidboot.selinux=permissive "
        "console=ttyS0 quiet nomodeset vmalloc=512M";
    std::string cpuModel = "qemu64,+ssse3,+sse4.1,+sse4.2";
    std::string gpu = "virtio-vga-gl";
    std::string display = "sdl,gl=on";
    int adbPort = 5555;
    bool usesHoudini = true;
    bool fakeProfile = true;
    std::vector<std::string> extraArgs;

    bool load(const std::filesystem::path& path);
};

}  // namespace vexora
