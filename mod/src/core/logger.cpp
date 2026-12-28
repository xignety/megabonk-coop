#include "core/logger.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>

namespace mbcoop::log {

namespace {
std::mutex g_mutex;
std::ofstream g_file;

void WriteLine(const char* level, const char* fmt, va_list args) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_file.is_open()) {
        return;
    }

    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &t);

    char timeStr[32];
    std::snprintf(timeStr, sizeof(timeStr), "%02d:%02d:%02d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);

    char msg[1024];
    std::vsnprintf(msg, sizeof(msg), fmt, args);

    g_file << "[" << timeStr << "] [" << level << "] " << msg << "\n";
    g_file.flush();
}
} // namespace

void Init(const std::string& logPath) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_file.open(logPath, std::ios::out | std::ios::trunc);
}

void Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.close();
    }
}

void Info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteLine("INFO", fmt, args);
    va_end(args);
}

void Warn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteLine("WARN", fmt, args);
    va_end(args);
}

void Error(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteLine("ERROR", fmt, args);
    va_end(args);
}

} // namespace mbcoop::log
