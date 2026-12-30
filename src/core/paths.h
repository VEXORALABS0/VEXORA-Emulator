// VEXORA Emulator — path helpers. Everything is rooted at the exe directory so the
// installer can drop the tree anywhere and the app self-locates.
#pragma once

#include <windows.h>
#include <filesystem>
#include <string>

namespace vexora::paths {

inline std::filesystem::path exePath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0) return {};
    return std::filesystem::path(std::wstring(buf, n));
}

inline std::filesystem::path exeDir() { return exePath().parent_path(); }
inline std::filesystem::path installRoot() { return exeDir(); }
inline std::filesystem::path configsDir() { return exeDir() / "configs"; }
inline std::filesystem::path keymapsDir() { return configsDir() / "keymaps"; }
// Canonical profile location is configs/<name>.json (e.g. configs/freefire.json).
// Legacy custom profiles may also live under configs/keymaps/<name>.json.
inline std::filesystem::path keymapPath(const std::string& profile) {
    return configsDir() / (profile + ".json");
}
inline std::filesystem::path legacyKeymapPath(const std::string& profile) {
    return keymapsDir() / (profile + ".json");
}
inline std::filesystem::path imageDir() { return exeDir() / "android-image"; }
inline std::filesystem::path toolsDir() { return exeDir() / "tools"; }
inline std::filesystem::path qemuDir() { return toolsDir() / "qemu"; }
inline std::filesystem::path platformToolsDir() { return toolsDir() / "platform-tools"; }
inline std::filesystem::path logsDir() { return exeDir() / "logs"; }
inline std::filesystem::path screenshotsDir() { return exeDir() / "screenshots"; }

inline std::filesystem::path settingsFile() { return configsDir() / "settings.json"; }
inline std::filesystem::path imageManifest() { return imageDir() / "manifest.json"; }
inline std::filesystem::path qemuExe() { return qemuDir() / "qemu-system-x86_64.exe"; }
inline std::filesystem::path adbExe() { return platformToolsDir() / "adb.exe"; }

inline std::string utf8(const std::filesystem::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

}  // namespace vexora::paths
