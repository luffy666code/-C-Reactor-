#pragma once

namespace live_server::log {

enum class LogLevel {
    DEBUG,
    INFO,
    WARN,
    ERROR
};

const char* toString(LogLevel level);

} // namespace live_server::log
