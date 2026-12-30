// VEXORA Emulator — image manifest loader.
#include "engine/vm_config.h"

#include <nlohmann/json.hpp>
#include <fstream>

namespace vexora {

bool ImageManifest::load(const std::filesystem::path& path) {
    std::ifstream f(path);
    if (!f) return false;
    nlohmann::json j;
    try {
        f >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object()) return false;

    auto str = [&](const char* k, const std::string& d) {
        auto it = j.find(k);
        return (it != j.end() && it->is_string()) ? it->get<std::string>() : d;
    };
    auto boolean = [&](const char* k, bool d) {
        auto it = j.find(k);
        return (it != j.end() && it->is_boolean()) ? it->get<bool>() : d;
    };
    auto integer = [&](const char* k, int d) {
        auto it = j.find(k);
        return (it != j.end() && it->is_number_integer()) ? it->get<int>() : d;
    };

    name = str("name", name);
    version = str("version", version);

    // Optional nested "image" object for filenames.
    if (auto it = j.find("image"); it != j.end() && it->is_object()) {
        auto& img = *it;
        auto g = [&](const char* k, const std::string& d) {
            auto f2 = img.find(k);
            return (f2 != img.end() && f2->is_string()) ? f2->get<std::string>() : d;
        };
        kernel = g("kernel", kernel);
        initrd = g("initrd", initrd);
        systemImg = g("systemImg", systemImg);
        systemFormat = g("systemFormat", systemFormat);
    }

    append = str("append", append);
    cpuModel = str("cpuModel", cpuModel);
    gpu = str("gpu", gpu);
    display = str("display", display);
    adbPort = integer("adbPort", adbPort);
    usesHoudini = boolean("usesHoudini", usesHoudini);
    fakeProfile = boolean("fakeProfile", fakeProfile);

    if (auto it = j.find("extraArgs"); it != j.end() && it->is_array()) {
        extraArgs.clear();
        for (const auto& a : *it) {
            if (a.is_string()) extraArgs.push_back(a.get<std::string>());
        }
    }
    return true;
}

}  // namespace vexora
