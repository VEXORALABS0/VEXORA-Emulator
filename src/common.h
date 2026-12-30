// VEXORA Emulator - shared primitives (strings, paths, time, filesystem).
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <windows.h>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vx {

std::wstring Widen(std::string_view utf8);
std::string Narrow(std::wstring_view wide);

// Directory of the running Vexora.exe (UTF-8, no trailing slash).
std::string ExeDir();

std::string JoinPath(std::string_view a, std::string_view b);
bool FileExists(const std::string& path);
bool DirExists(const std::string& path);
bool EnsureDir(const std::string& path);
bool ReadTextFile(const std::string& path, std::string& out);
bool WriteTextFile(const std::string& path, const std::string& content);

std::string FormatString(const char* fmt, ...);
uint64_t NowMs();
void SleepMs(int ms);
std::string TimestampForFile();  // "YYYYMMDD_HHMMSS" local time

// Resolve an executable on PATH or an absolute path; returns empty when not found.
std::string ResolveExecutable(const std::string& nameOrPath);

}  // namespace vx
