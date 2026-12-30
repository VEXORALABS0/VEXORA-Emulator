// VEXORA Emulator — subprocess implementation.
#include "core/process.h"

#include <windows.h>

namespace vexora {

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string quoteWinArg(const std::string& arg) {
    if (arg.empty()) return "\"\"";
    bool needQuotes = arg.find_first_of(" \t\n\v\"") != std::string::npos;
    if (!needQuotes) return arg;

    std::string out;
    out.push_back('"');
    for (auto it = arg.begin();; ++it) {
        size_t backslashes = 0;
        while (it != arg.end() && *it == '\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            out.append(backslashes * 2, '\\');
            break;
        }
        if (*it == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
        } else {
            out.append(backslashes, '\\');
            out.push_back(*it);
        }
    }
    out.push_back('"');
    return out;
}

std::string buildCommandLine(const std::string& exe, const std::vector<std::string>& args) {
    std::string cl = quoteWinArg(exe);
    for (const auto& a : args) {
        cl.push_back(' ');
        cl += quoteWinArg(a);
    }
    return cl;
}

ProcessResult runProcess(const std::string& cmdLine, bool captureOutput) {
    ProcessResult result;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (captureOutput) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
            return result;
        }
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (captureOutput) {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = writePipe;
        si.hStdError = writePipe;
        si.hStdInput = nullptr;
    }

    PROCESS_INFORMATION pi{};
    std::wstring wcmd = utf8ToWide(cmdLine);
    std::vector<wchar_t> mutableCmd(wcmd.begin(), wcmd.end());
    mutableCmd.push_back(L'\0');

    BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr,
                             captureOutput ? TRUE : FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (writePipe) {
        CloseHandle(writePipe);
    }
    if (!ok) {
        if (readPipe) CloseHandle(readPipe);
        return result;
    }

    result.started = true;

    if (captureOutput && readPipe) {
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(readPipe, buf, sizeof(buf) - 1, &got, nullptr) && got > 0) {
            result.output.append(buf, got);
        }
        CloseHandle(readPipe);
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    result.exitCode = static_cast<int>(code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return result;
}

}  // namespace vexora
