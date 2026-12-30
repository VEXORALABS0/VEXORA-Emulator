// VEXORA Emulator — QEMU launcher implementation.
#include "engine/qemu_launcher.h"

#include <winioctl.h>

#include <algorithm>
#include <filesystem>
#include <vector>

#include "core/logger.h"
#include "core/process.h"
#include "core/paths.h"

namespace vexora {

namespace {

BOOL CALLBACK closeWindowsProc(HWND hwnd, LPARAM lParam) {
    DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == targetPid) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void closeProcessWindows(DWORD pid) {
    EnumWindows(closeWindowsProc, static_cast<LPARAM>(pid));
}

// Child inherits the parent environment. QEMU/SDL look at these when loading ANGLE.
void configureChildEnvironment(const VmConfig& cfg) {
    SetEnvironmentVariableW(L"ANGLE_DEFAULT_PLATFORM", L"d3d11");
    // Keep the guest renderer pinned to ANGLE's DirectX 11 backend.
    if (cfg.renderer == "angle_dx9") {
        SetEnvironmentVariableW(L"ANGLE_DEFAULT_PLATFORM", L"d3d9");
    }
}

}  // namespace

QemuLauncher::~QemuLauncher() {
    stop(true);
}

std::string QemuLauncher::buildCommandLine(const VmConfig& cfg) {
    std::vector<std::string> a;
    auto add = [&](const std::string& s) { a.push_back(s); };

    add("-name");
    add("VEXORA");

    add("-machine");
    add(std::string("q35,accel=") + (cfg.whpx ? "whpx" : "tcg"));
    if (!cfg.whpx) {
        add("-accel");
        add("tcg,thread=multi");
    }

    add("-cpu");
    add(cfg.cpuModel);
    add("-smp");
    add(std::to_string(cfg.cpuCores));
    add("-m");
    add(std::to_string(cfg.ramMB) + "M");

    add("-kernel");
    add(cfg.kernel);
    add("-initrd");
    add(cfg.initrd);
    add("-append");
    add(cfg.append);

    add("-drive");
    add("file=" + cfg.systemImg + ",format=" + cfg.systemFormat + ",if=virtio,readonly=on,index=0");
    if (!cfg.userdataImg.empty()) {
        add("-drive");
        add("file=" + cfg.userdataImg + ",format=raw,if=virtio,index=1");
    }

    // Port-forward guest ADB (5555) to a host loopback port.
    add("-netdev");
    add("user,id=net0,hostfwd=tcp:127.0.0.1:" + std::to_string(cfg.adbPort) + "-:5555");
    add("-device");
    add("virtio-net-pci,netdev=net0");

    add("-device");
    add(cfg.gpu);

    if (!cfg.headless) {
        add("-display");
        add(cfg.display);
    } else {
        add("-display");
        add("none");
        add("-serial");
        add("stdio");
    }

    add("-device");
    add("qemu-xhci");
    add("-device");
    add("usb-tablet");

    add("-rtc");
    add("base=utc");
    add("-no-reboot");

    for (const auto& extra : cfg.extraArgs) {
        add(extra);
    }

    return vexora::buildCommandLine(cfg.qemuExe, a);
}

bool QemuLauncher::start(const VmConfig& cfg, std::string& errOut) {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (isRunning()) {
        errOut = "engine already running";
        return false;
    }
    if (cfg.qemuExe.empty() || !std::filesystem::exists(cfg.qemuExe)) {
        errOut = "QEMU binary not found: " + cfg.qemuExe;
        return false;
    }
    if (!std::filesystem::exists(cfg.kernel)) {
        errOut = "guest kernel not found: " + cfg.kernel;
        return false;
    }
    if (!std::filesystem::exists(cfg.systemImg)) {
        errOut = "guest system image not found: " + cfg.systemImg;
        return false;
    }

    // Put the QEMU/ANGLE directory on PATH so its DLLs resolve for the child.
    {
        std::wstring pathEnv;
        wchar_t buf[32768];
        DWORD n = GetEnvironmentVariableW(L"PATH", buf, 32768);
        if (n > 0) pathEnv.assign(buf, n);
        std::wstring qdir = utf8ToWide(paths::qemuDir().string());
        std::wstring tools = utf8ToWide(paths::toolsDir().string());
        pathEnv = qdir + L";" + tools + L";" + pathEnv;
        SetEnvironmentVariableW(L"PATH", pathEnv.c_str());
    }
    configureChildEnvironment(cfg);

    // Sparse userdata disk (1 GiB logical, grows on write). Only allocated once.
    if (!cfg.userdataImg.empty() && !std::filesystem::exists(cfg.userdataImg)) {
        std::wstring wpath = utf8ToWide(cfg.userdataImg);
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE};
        HANDLE h = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, &sa, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_SPARSE_FILE, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD bytesReturned = 0;
            DeviceIoControl(h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &bytesReturned, nullptr);
            LARGE_INTEGER size{};
            size.QuadPart = 1024LL * 1024LL * 1024LL;  // 1 GiB logical
            SetFilePointerEx(h, size, nullptr, FILE_BEGIN);
            SetEndOfFile(h);
            CloseHandle(h);
            logInfo("created sparse userdata disk (1 GiB logical)");
        } else {
            logWarn("could not create userdata disk (err=%lu)", static_cast<unsigned long>(GetLastError()));
        }
    }

    lastCmd_ = buildCommandLine(cfg);
    logInfo("launching engine: %s", lastCmd_.c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring wcmd = utf8ToWide(lastCmd_);
    std::vector<wchar_t> mutableCmd(wcmd.begin(), wcmd.end());
    mutableCmd.push_back(L'\0');

    std::wstring workDir = utf8ToWide(cfg.workDir.empty() ? paths::installRoot().string() : cfg.workDir);
    BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr,
                             workDir.empty() ? nullptr : workDir.c_str(), &si, &pi);
    if (!ok) {
        errOut = "CreateProcess failed: " + std::to_string(GetLastError());
        logErr("engine launch failed: %s", errOut.c_str());
        return false;
    }

    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    pid_ = pi.dwProcessId;
    logInfo("engine started pid=%lu", static_cast<unsigned long>(pid_));
    return true;
}

void QemuLauncher::stop(bool force) {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (!process_) {
        pid_ = 0;
        return;
    }

    if (!force) {
        closeProcessWindows(pid_);
        DWORD wait = WaitForSingleObject(process_, 3000);
        if (wait == WAIT_OBJECT_0) {
            CloseHandle(process_);
            process_ = nullptr;
            pid_ = 0;
            logInfo("engine stopped gracefully");
            return;
        }
    }

    TerminateProcess(process_, 0);
    WaitForSingleObject(process_, 2000);
    CloseHandle(process_);
    process_ = nullptr;
    pid_ = 0;
    logInfo("engine terminated (force=%d)", force ? 1 : 0);
}

bool QemuLauncher::isRunning() {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (!process_) return false;
    DWORD code = 0;
    if (GetExitCodeProcess(process_, &code) && code != STILL_ACTIVE) {
        CloseHandle(process_);
        process_ = nullptr;
        pid_ = 0;
        return false;
    }
    return true;
}

}  // namespace vexora
