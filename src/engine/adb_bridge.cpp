// VEXORA Emulator — ADB bridge implementation.
#include "engine/adb_bridge.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

#include "core/logger.h"
#include "core/process.h"

namespace vexora {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

}  // namespace

bool AdbBridge::runAdb(const std::vector<std::string>& args, std::string& out, int* exitCode) {
    if (adbPath_.empty() || !std::filesystem::exists(adbPath_)) {
        out = "adb.exe not found: " + adbPath_;
        return false;
    }
    std::vector<std::string> full;
    if (!serial_.empty()) {
        full.push_back("-s");
        full.push_back(serial_);
    }
    full.insert(full.end(), args.begin(), args.end());
    std::string cmd = buildCommandLine(adbPath_, full);
    ProcessResult r = runProcess(cmd, true);
    out = r.output;
    if (exitCode) *exitCode = r.exitCode;
    return r.started && r.exitCode == 0;
}

bool AdbBridge::connect(int port, std::string* out) {
    serial_ = "127.0.0.1:" + std::to_string(port);
    std::string log;
    std::vector<std::string> args = {"connect", serial_};
    runAdb(args, log);
    if (out) *out = log;
    return log.find("connected") != std::string::npos;
}

bool AdbBridge::isDeviceOnline() {
    std::string out;
    std::vector<std::string> args = {"get-state"};
    runAdb(args, out);
    return trim(out) == "device";
}

bool AdbBridge::enableRoot(std::string* out) {
    // `adb root` is a no-op on user builds and restarts adbd on userdebug (Android-x86).
    // It drops the USB/TCP transport for ~1s, so wait briefly and reconnect.
    if (adbPath_.empty() || !std::filesystem::exists(adbPath_)) return false;
    const std::string connectedSerial = serial_;
    std::string log;
    bool ok = runAdb({"root"}, log);
    std::string probe;
    runAdb({"shell", "id"}, probe);
    bool rooted = probe.find("uid=0") != std::string::npos;
    if (ok || rooted) {
        // Re-establish the TCP transport after adbd restarts.
        serial_.clear();
        std::vector<std::string> args = {"connect", connectedSerial};
        std::string conn;
        runAdb(args, conn);
        serial_ = connectedSerial;
        for (int i = 0; i < 10 && !isDeviceOnline(); ++i) Sleep(250);
    }
    if (out) *out = log + probe;
    return rooted;
}

bool AdbBridge::installApk(const std::string& apkPath, std::string& outLog) {
    std::vector<std::string> args = {"install", "-r", apkPath};
    bool ok = runAdb(args, outLog);
    return ok && outLog.find("Success") != std::string::npos;
}

bool AdbBridge::startApp(const std::string& package) {
    std::string out;
    std::vector<std::string> args = {"shell", "monkey", "-p", package, "-c",
                                     "android.intent.category.LAUNCHER", "1"};
    runAdb(args, out);
    return out.find("Events injected") != std::string::npos || out.find("injected") != std::string::npos;
}

bool AdbBridge::forceStop(const std::string& package) {
    std::string out;
    std::vector<std::string> args = {"shell", "am", "force-stop", package};
    return runAdb(args, out);
}

bool AdbBridge::screenshot(const std::string& outPng) {
    std::string out;
    {
        std::vector<std::string> args = {"shell", "screencap", "-p", "/sdcard/vexora_shot.png"};
        runAdb(args, out);
    }
    {
        std::vector<std::string> args = {"pull", "/sdcard/vexora_shot.png", outPng};
        if (!runAdb(args, out)) return false;
    }
    {
        std::vector<std::string> args = {"shell", "rm", "-f", "/sdcard/vexora_shot.png"};
        runAdb(args, out);
    }
    return std::filesystem::exists(outPng);
}

bool AdbBridge::keyEvent(int keyCode) {
    std::string out;
    std::vector<std::string> args = {"shell", "input", "keyevent", std::to_string(keyCode)};
    return runAdb(args, out);
}

std::string AdbBridge::shell(const std::string& cmd) {
    std::string out;
    std::vector<std::string> args = {"shell", cmd};
    runAdb(args, out);
    return out;
}

bool AdbBridge::spawnPersistent(const std::vector<std::string>& args) {
    if (!shellProc_.hProcess) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE inRead = nullptr, inWrite = nullptr;
        if (!CreatePipe(&inRead, &inWrite, &sa, 0)) return false;
        SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = inRead;
        si.hStdOutput = nullptr;
        si.hStdError = nullptr;

        std::vector<std::string> full;
        if (!serial_.empty()) {
            full.push_back("-s");
            full.push_back(serial_);
        }
        full.insert(full.end(), args.begin(), args.end());
        std::string cmd = buildCommandLine(adbPath_, full);
        std::wstring wcmd = utf8ToWide(cmd);
        std::vector<wchar_t> mutableCmd(wcmd.begin(), wcmd.end());
        mutableCmd.push_back(L'\0');

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(inRead);
        if (!ok) {
            CloseHandle(inWrite);
            return false;
        }
        CloseHandle(pi.hThread);
        shellProc_ = pi;
        shellStdin_ = inWrite;
    }
    return true;
}

bool AdbBridge::openInputShell() {
    if (hasInputShell()) return true;
    return spawnPersistent({"shell"});
}

void AdbBridge::closeInputShell() {
    if (shellStdin_) {
        // Send exit so the guest shell terminates cleanly.
        const char* bye = "exit\n";
        DWORD written = 0;
        WriteFile(shellStdin_, bye, static_cast<DWORD>(strlen(bye)), &written, nullptr);
        CloseHandle(shellStdin_);
        shellStdin_ = nullptr;
    }
    if (shellProc_.hProcess) {
        WaitForSingleObject(shellProc_.hProcess, 1000);
        TerminateProcess(shellProc_.hProcess, 0);
        CloseHandle(shellProc_.hProcess);
        shellProc_ = {};
    }
}

bool AdbBridge::writeToInputShell(const std::string& cmd) {
    if (!hasInputShell()) return false;
    std::string line = cmd + "\n";
    DWORD written = 0;
    return WriteFile(shellStdin_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) && written > 0;
}

}  // namespace vexora
