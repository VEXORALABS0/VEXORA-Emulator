// VEXORA Emulator - shared primitives (strings, paths, time, filesystem).
#include "common.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <ctime>

namespace vx {

std::wstring Widen(std::string_view utf8) {
  if (utf8.empty()) return std::wstring();
  const int size = static_cast<int>(utf8.size());
  int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0);
  if (len <= 0) return std::wstring();
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, out.data(), len);
  return out;
}

std::string Narrow(std::wstring_view wide) {
  if (wide.empty()) return std::string();
  const int size = static_cast<int>(wide.size());
  int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), size, nullptr, 0, nullptr, nullptr);
  if (len <= 0) return std::string();
  std::string out(static_cast<size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), size, out.data(), len, nullptr, nullptr);
  return out;
}

std::string ExeDir() {
  std::vector<wchar_t> buf(1024);
  DWORD n = 0;
  for (;;) {
    n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0) return std::string();
    if (n < static_cast<DWORD>(buf.size())) break;
    if (buf.size() >= 32768) break;
    buf.resize(buf.size() * 2);
  }
  std::wstring full(buf.data(), n);
  size_t slash = full.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return std::string();
  full.resize(slash);
  std::string out = Narrow(full);
  while (out.size() > 3 && (out.back() == '\\' || out.back() == '/')) out.pop_back();
  return out;
}

std::string JoinPath(std::string_view a, std::string_view b) {
  std::string bs(b);
  for (char& c : bs) {
    if (c == '/') c = '\\';
  }
  if (bs.empty()) return std::string(a);
  const bool bAbs = (bs.size() >= 2 && bs[1] == ':') ||
                    (bs.size() >= 2 && bs[0] == '\\' && bs[1] == '\\') ||
                    (!bs.empty() && bs[0] == '\\');
  if (bAbs) return bs;

  std::string as(a);
  for (char& c : as) {
    if (c == '/') c = '\\';
  }
  while (as.size() > 3 && !as.empty() && as.back() == '\\') as.pop_back();
  size_t start = 0;
  while (start < bs.size() && bs[start] == '\\') ++start;
  std::string tail = bs.substr(start);
  if (as.empty()) return tail;
  if (as.back() == '\\') return as + tail;
  return as + "\\" + tail;
}

bool FileExists(const std::string& path) {
  if (path.empty()) return false;
  DWORD attrs = GetFileAttributesW(Widen(path).c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) return false;
  return (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool DirExists(const std::string& path) {
  if (path.empty()) return false;
  DWORD attrs = GetFileAttributesW(Widen(path).c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) return false;
  return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool EnsureDir(const std::string& path) {
  if (path.empty()) return false;
  std::string p(path);
  for (char& c : p) {
    if (c == '/') c = '\\';
  }
  while (p.size() > 3 && p.back() == '\\') p.pop_back();
  if (DirExists(p)) return true;

  size_t start = 0;
  if (p.size() >= 2 && p[1] == ':') start = 2;
  if (p.size() > start && p[start] == '\\') ++start;
  if (start >= p.size()) {
    // Drive root such as "C:" -> treat as "C:\".
    if (p.size() == 2 && p[1] == ':') p.push_back('\\');
    return DirExists(p);
  }

  for (size_t i = start; i < p.size(); ++i) {
    if (p[i] != '\\') continue;
    if (i > start) {
      std::string sub = p.substr(0, i);
      CreateDirectoryW(Widen(sub).c_str(), nullptr);
    }
  }
  if (!CreateDirectoryW(Widen(p).c_str(), nullptr)) {
    DWORD e = GetLastError();
    if (e != ERROR_ALREADY_EXISTS) return DirExists(p);
  }
  return DirExists(p);
}

bool ReadTextFile(const std::string& path, std::string& out) {
  out.clear();
  if (path.empty()) return false;
  HANDLE h = CreateFileW(Widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  char buf[65536];
  for (;;) {
    DWORD got = 0;
    if (!ReadFile(h, buf, static_cast<DWORD>(sizeof(buf)), &got, nullptr)) {
      CloseHandle(h);
      return false;
    }
    if (got == 0) break;
    out.append(buf, static_cast<size_t>(got));
  }
  CloseHandle(h);
  return true;
}

bool WriteTextFile(const std::string& path, const std::string& content) {
  if (path.empty()) return false;
  HANDLE h = CreateFileW(Widen(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  size_t total = 0;
  while (total < content.size()) {
    const size_t left = content.size() - total;
    const DWORD chunk = static_cast<DWORD>(std::min<size_t>(left, 0x100000));
    DWORD wrote = 0;
    if (!WriteFile(h, content.data() + total, chunk, &wrote, nullptr) || wrote == 0) {
      CloseHandle(h);
      return false;
    }
    total += static_cast<size_t>(wrote);
  }
  CloseHandle(h);
  return true;
}

std::string FormatString(const char* fmt, ...) {
  char buf[4096];
  va_list ap;
  va_start(ap, fmt);
  int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n < 0) return std::string();
  buf[sizeof(buf) - 1] = '\0';
  return std::string(buf);
}

uint64_t NowMs() {
  return static_cast<uint64_t>(GetTickCount64());
}

void SleepMs(int ms) {
  if (ms > 0) Sleep(static_cast<DWORD>(ms));
}

std::string TimestampForFile() {
  time_t now = time(nullptr);
  tm tmv{};
#ifdef _MSC_VER
  localtime_s(&tmv, &now);
#else
  const tm* lt = std::localtime(&now);
  if (lt) tmv = *lt;
#endif
  char buf[32];
  if (strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", &tmv) == 0) return std::string();
  return std::string(buf);
}

std::string ResolveExecutable(const std::string& nameOrPath) {
  if (nameOrPath.empty()) return std::string();
  if (nameOrPath.find('\\') != std::string::npos || nameOrPath.find('/') != std::string::npos) {
    return FileExists(nameOrPath) ? nameOrPath : std::string();
  }
  const std::wstring wname = Widen(nameOrPath);
  wchar_t buf[4096];
  const DWORD cap = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
  DWORD n = SearchPathW(nullptr, wname.c_str(), L".exe", cap, buf, nullptr);
  if (n == 0 || n >= cap) {
    n = SearchPathW(nullptr, wname.c_str(), nullptr, cap, buf, nullptr);
  }
  if (n == 0 || n >= cap) return std::string();
  return Narrow(std::wstring_view(buf, static_cast<size_t>(n)));
}

}  // namespace vx
