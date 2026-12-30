// VEXORA Emulator — subprocess helpers (CreateProcess wrapper with captured output).
#pragma once

#include <string>
#include <vector>

namespace vexora {

struct ProcessResult {
    bool started = false;
    int exitCode = -1;
    std::string output;  // combined stdout + stderr (UTF-8)
};

std::wstring utf8ToWide(const std::string& s);
std::string wideToUtf8(const std::wstring& w);

// Quote a single argument using the Windows CommandLineToArgvW rules.
std::string quoteWinArg(const std::string& arg);

// Join exe + args into a single command line string.
std::string buildCommandLine(const std::string& exe, const std::vector<std::string>& args);

// Run a command line and wait for it to finish. If captureOutput is true the combined
// stdout/stderr is read into result.output. The child console window is hidden.
ProcessResult runProcess(const std::string& cmdLine, bool captureOutput = true);

}  // namespace vexora
