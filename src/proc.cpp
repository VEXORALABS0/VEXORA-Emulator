// VEXORA Emulator - console-less child process helpers.
#include "proc.h"

#include <algorithm>
#include <thread>
#include <vector>

namespace vx {
namespace {

constexpr DWORD kPipeBufferSize = 64 * 1024;

void CloseHandleSafe(HANDLE& h) {
  if (h != nullptr && h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
  }
  h = nullptr;
}

}  // namespace

std::wstring QuoteArg(const std::wstring& arg) {
  const bool needQuote = arg.empty() || arg.find_first_of(L" \t\"") != std::wstring::npos;
  std::wstring out;
  out.reserve(arg.size() + 4);
  if (needQuote) out.push_back(L'"');
  size_t backslashes = 0;
  for (size_t i = 0; i < arg.size(); ++i) {
    const wchar_t c = arg[i];
    if (c == L'\\') {
      ++backslashes;
      continue;
    }
    if (c == L'"') {
      out.append(backslashes * 2 + 1, L'\\');
      out.push_back(L'"');
      backslashes = 0;
      continue;
    }
    if (backslashes > 0) {
      out.append(backslashes, L'\\');
      backslashes = 0;
    }
    out.push_back(c);
  }
  if (backslashes > 0) {
    out.append(needQuote ? backslashes * 2 : backslashes, L'\\');
  }
  if (needQuote) out.push_back(L'"');
  return out;
}

ProcResult RunProcess(const std::wstring& cmdLine, const std::string& stdinData,
                      DWORD timeoutMs, const std::wstring& workDir) {
  ProcResult res;

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;

  HANDLE inRead = nullptr, inWrite = nullptr;
  HANDLE outRead = nullptr, outWrite = nullptr;
  HANDLE errRead = nullptr, errWrite = nullptr;

  if (!CreatePipe(&inRead, &inWrite, &sa, kPipeBufferSize)) return res;
  if (!CreatePipe(&outRead, &outWrite, &sa, kPipeBufferSize)) {
    CloseHandleSafe(inRead);
    CloseHandleSafe(inWrite);
    return res;
  }
  if (!CreatePipe(&errRead, &errWrite, &sa, kPipeBufferSize)) {
    CloseHandleSafe(inRead);
    CloseHandleSafe(inWrite);
    CloseHandleSafe(outRead);
    CloseHandleSafe(outWrite);
    return res;
  }

  // Only the child ends of the pipes stay inheritable.
  SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdInput = inRead;
  si.hStdOutput = outWrite;
  si.hStdError = errWrite;

  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  const wchar_t* cwd = workDir.empty() ? nullptr : workDir.c_str();
  const BOOL created = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                                      CREATE_NO_WINDOW, nullptr, cwd, &si, &pi);

  // Parent no longer needs the child's ends of the pipes.
  CloseHandleSafe(inRead);
  CloseHandleSafe(outWrite);
  CloseHandleSafe(errWrite);

  if (!created) {
    CloseHandleSafe(inWrite);
    CloseHandleSafe(outRead);
    CloseHandleSafe(errRead);
    return res;
  }
  res.launched = true;

  // Feed stdin on a helper thread so a large payload can never deadlock the
  // stdout/stderr drain below. The write end is always closed afterwards.
  std::thread writer;
  if (stdinData.empty()) {
    CloseHandleSafe(inWrite);
  } else {
    HANDLE writeHandle = inWrite;
    inWrite = nullptr;  // ownership moves to the writer thread
    writer = std::thread([writeHandle, data = stdinData]() {
      const char* ptr = data.data();
      size_t left = data.size();
      while (left > 0) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(left, 65536));
        DWORD written = 0;
        if (!WriteFile(writeHandle, ptr, chunk, &written, nullptr) || written == 0) break;
        ptr += written;
        left -= static_cast<size_t>(written);
      }
      CloseHandle(writeHandle);
    });
  }

  const uint64_t startMs = GetTickCount64();
  uint64_t exitedAtMs = 0;
  bool exited = false;
  bool timedOut = false;
  bool outOpen = true;
  bool errOpen = true;
  char buf[8192];

  auto pump = [&](HANDLE& h, bool& open, std::string& dst) {
    if (!open) return;
    for (;;) {
      DWORD avail = 0;
      if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) {
        CloseHandleSafe(h);
        open = false;
        return;
      }
      if (avail == 0) return;
      const DWORD want = avail < static_cast<DWORD>(sizeof(buf)) ? avail
                                                                  : static_cast<DWORD>(sizeof(buf));
      DWORD got = 0;
      if (!ReadFile(h, buf, want, &got, nullptr) || got == 0) {
        CloseHandleSafe(h);
        open = false;
        return;
      }
      dst.append(buf, static_cast<size_t>(got));
      if (got < want) return;
    }
  };

  for (;;) {
    pump(outRead, outOpen, res.out);
    pump(errRead, errOpen, res.err);

    if (!exited) {
      if (WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT) {
        exited = true;
        exitedAtMs = GetTickCount64();
      }
    }

    if (exited) {
      // Final pass: pull whatever is still buffered after process exit.
      pump(outRead, outOpen, res.out);
      pump(errRead, errOpen, res.err);
      if (!outOpen && !errOpen) break;
      // A grandchild may still hold a pipe handle open; do not wait forever.
      if (GetTickCount64() - exitedAtMs >= 500) {
        CloseHandleSafe(outRead);
        CloseHandleSafe(errRead);
        outOpen = false;
        errOpen = false;
        break;
      }
    }

    if (!exited && timeoutMs != 0 && GetTickCount64() - startMs >= timeoutMs) {
      timedOut = true;
      TerminateProcess(pi.hProcess, 1);
      WaitForSingleObject(pi.hProcess, 1000);
      exited = true;
      pump(outRead, outOpen, res.out);
      pump(errRead, errOpen, res.err);
      break;
    }

    Sleep(3);
  }

  res.timedOut = timedOut;
  DWORD exitCode = 0;
  if (GetExitCodeProcess(pi.hProcess, &exitCode)) {
    res.exitCode = static_cast<int>(exitCode);
  } else {
    res.exitCode = -1;
  }
  if (timedOut && res.exitCode == STILL_ACTIVE) res.exitCode = -1;

  CloseHandleSafe(outRead);
  CloseHandleSafe(errRead);
  CloseHandleSafe(inWrite);
  CloseHandleSafe(pi.hThread);
  CloseHandleSafe(pi.hProcess);
  if (writer.joinable()) writer.join();
  return res;
}

PipeProcess::~PipeProcess() {
  Close();
}

bool PipeProcess::Start(const std::wstring& cmdLine, const std::wstring& workDir) {
  Close();

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;

  HANDLE inRead = nullptr;
  HANDLE inWrite = nullptr;
  if (!CreatePipe(&inRead, &inWrite, &sa, kPipeBufferSize)) return false;
  SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

  HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (nul == INVALID_HANDLE_VALUE) {
    CloseHandleSafe(inRead);
    CloseHandleSafe(inWrite);
    return false;
  }

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdInput = inRead;
  si.hStdOutput = nul;
  si.hStdError = nul;

  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
  mutableCmd.push_back(L'\0');

  const wchar_t* cwd = workDir.empty() ? nullptr : workDir.c_str();
  const BOOL created = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                                      CREATE_NO_WINDOW, nullptr, cwd, &si, &pi);

  CloseHandleSafe(inRead);
  CloseHandleSafe(nul);

  if (!created) {
    CloseHandleSafe(inWrite);
    return false;
  }
  CloseHandleSafe(pi.hThread);
  process_ = pi.hProcess;
  stdin_ = inWrite;
  pid_ = pi.dwProcessId;
  return true;
}

bool PipeProcess::WriteAll(const std::string& data) {
  if (stdin_ == nullptr || stdin_ == INVALID_HANDLE_VALUE) return false;
  size_t offset = 0;
  while (offset < data.size()) {
    const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - offset, 65536));
    DWORD written = 0;
    if (!WriteFile(stdin_, data.data() + offset, chunk, &written, nullptr) || written == 0) {
      return false;
    }
    offset += static_cast<size_t>(written);
  }
  return true;
}

bool PipeProcess::WriteLine(const std::string& line) {
  std::string payload = line;
  payload.push_back('\n');
  return WriteAll(payload);
}

bool PipeProcess::Running() const {
  if (process_ == nullptr || process_ == INVALID_HANDLE_VALUE) return false;
  return WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
}

void PipeProcess::Close() {
  CloseHandleSafe(stdin_);
  if (process_ != nullptr && process_ != INVALID_HANDLE_VALUE) {
    if (WaitForSingleObject(process_, 300) == WAIT_TIMEOUT) {
      TerminateProcess(process_, 1);
      WaitForSingleObject(process_, 1000);
    }
    CloseHandle(process_);
  }
  process_ = nullptr;
  stdin_ = nullptr;
  pid_ = 0;
}

}  // namespace vx
