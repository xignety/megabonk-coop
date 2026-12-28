#pragma once

#include <string>

namespace mbcoop::log {

void Init(const std::string& logPath);
void Shutdown();
void Info(const char* fmt, ...);
void Warn(const char* fmt, ...);
void Error(const char* fmt, ...);

} // namespace mbcoop::log
