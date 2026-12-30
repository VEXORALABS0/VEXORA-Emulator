// VEXORA Emulator - console-less child process helpers.
#pragma once
#include "common.h"

namespace vx {

struct ProcResult {
  bool launched = false;
  bool timedOut = false;
  int exitCode = -1;
  std::string out;
  std::string err;
};

// Quote one argument for a Windows command line.
std::wstring QuoteArg(const std::wstring& arg);

// Run a process without showing a console window, capturing stdout/stderr.
// stdinData is piped to the child and then closed. timeoutMs == 0 waits forever.
ProcResult RunProcess(const std::wstring& cmdLine, const std::string& stdinData = {},
                      DWORD timeoutMs = 15000, const std::wstring& workDir = L"");

// Long-lived child with a write-only stdin pipe (stdout/stderr go to NUL).
// Used to keep a persistent `adb shell` alive for low-latency sendevent batches.
class PipeProcess {
 public:
  PipeProcess() = default;
  ~PipeProcess();
  PipeProcess(const PipeProcess&) = delete;
  PipeProcess& operator=(const PipeProcess&) = delete;

  bool Start(const std::wstring& cmdLine, const std::wstring& workDir = L"");
  bool WriteAll(const std::string& data);
  bool WriteLine(const std::string& line);
  bool Running() const;
  void Close();
  DWORD Pid() const { return pid_; }

 private:
  HANDLE process_ = nullptr;
  HANDLE stdin_ = nullptr;
  DWORD pid_ = 0;
};

}  // namespace vx
