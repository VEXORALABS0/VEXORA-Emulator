// VEXORA Emulator — logger implementation.
#include "core/logger.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace vexora {

namespace {
std::mutex g_logMutex;
}

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

void Logger::init(const std::string& logFilePath) {
    std::lock_guard<std::mutex> lk(g_logMutex);
    if (file_) {
        fclose(static_cast<FILE*>(file_));
        file_ = nullptr;
    }
    FILE* f = std::fopen(logFilePath.c_str(), "a");
    file_ = f;
}

void Logger::write(const char* level, const char* fmt, va_list args) {
    char msg[2048];
    std::vsnprintf(msg, sizeof(msg), fmt, args);

    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[2304];
    std::snprintf(line, sizeof(line), "[%04u-%02u-%02u %02u:%02u:%02u] [%s] %s\n",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, level, msg);

    OutputDebugStringA(line);

    std::lock_guard<std::mutex> lk(g_logMutex);
    if (file_) {
        std::fputs(line, static_cast<FILE*>(file_));
        std::fflush(static_cast<FILE*>(file_));
    } else {
        std::fputs(line, stderr);
    }
}

}  // namespace vexora
