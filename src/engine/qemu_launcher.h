// VEXORA Emulator — QEMU x86_64 launcher wrapper (WHPX with TCG fallback).
#pragma once

#include <windows.h>
#include <mutex>
#include <string>

#include "engine/vm_config.h"

namespace vexora {

class QemuLauncher {
public:
    ~QemuLauncher();

    // Build the QEMU command line for cfg (does not need a running engine).
    static std::string buildCommandLine(const VmConfig& cfg);

    // Spawn QEMU. Returns false and fills errOut on failure.
    bool start(const VmConfig& cfg, std::string& errOut);

    // Stop the running guest. force=true terminates immediately; otherwise asks the
    // guest window(s) to close first and falls back to terminate after a timeout.
    void stop(bool force);

    bool isRunning();
    DWORD pid() const {
        std::lock_guard<std::recursive_mutex> lk(mtx_);
        return pid_;
    }
    const std::string& commandLine() const { return lastCmd_; }

private:
    HANDLE process_ = nullptr;
    DWORD pid_ = 0;
    std::string lastCmd_;
    mutable std::recursive_mutex mtx_;
};

}  // namespace vexora
