// VEXORA Emulator — tiny thread-safe logger writing to logs/vexora.log.
#pragma once

#include <cstdarg>
#include <string>

namespace vexora {

class Logger {
public:
    static Logger& instance();

    void init(const std::string& logFilePath);
    void info(const char* fmt, ...);
    void warn(const char* fmt, ...);
    void err(const char* fmt, ...);

private:
    Logger() = default;
    void write(const char* level, const char* fmt, va_list args);

    void* file_ = nullptr;  // FILE* kept opaque to avoid <cstdio> in header
};

inline void logInfo(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    Logger::instance().write("INFO", fmt, a);
    va_end(a);
}
inline void logWarn(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    Logger::instance().write("WARN", fmt, a);
    va_end(a);
}
inline void logErr(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    Logger::instance().write("ERR ", fmt, a);
    va_end(a);
}

}  // namespace vexora
