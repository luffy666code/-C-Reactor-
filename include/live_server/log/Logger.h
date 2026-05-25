#pragma once

#include "live_server/log/AsyncLogger.h"
#include "live_server/log/LogLevel.h"

#include <memory>
#include <mutex>
#include <string>

namespace live_server::log {

class Logger {
public:
    static Logger& instance();

    bool start(const std::string& filePath);
    void stop();
    void log(LogLevel level, const std::string& message, const char* file, int line);

private:
    Logger() = default;

    std::string format(LogLevel level, const std::string& message, const char* file, int line);

    std::mutex mutex_;
    std::unique_ptr<AsyncLogger> asyncLogger_;
};

} // namespace live_server::log

#define LOG_DEBUG(message) ::live_server::log::Logger::instance().log(::live_server::log::LogLevel::DEBUG, (message), __FILE__, __LINE__)
#define LOG_INFO(message) ::live_server::log::Logger::instance().log(::live_server::log::LogLevel::INFO, (message), __FILE__, __LINE__)
#define LOG_WARN(message) ::live_server::log::Logger::instance().log(::live_server::log::LogLevel::WARN, (message), __FILE__, __LINE__)
#define LOG_ERROR(message) ::live_server::log::Logger::instance().log(::live_server::log::LogLevel::ERROR, (message), __FILE__, __LINE__)
