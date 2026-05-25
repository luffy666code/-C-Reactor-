#include "live_server/log/Logger.h"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <thread>

namespace live_server::log {

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

bool Logger::start(const std::string& filePath) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (asyncLogger_) {
        return true;
    }

    auto logger = std::make_unique<AsyncLogger>(filePath);
    if (!logger->start()) {
        return false;
    }
    asyncLogger_ = std::move(logger);
    return true;
}

void Logger::stop() {
    std::unique_ptr<AsyncLogger> logger;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        logger = std::move(asyncLogger_);
    }

    if (logger) {
        logger->stop();
    }
}

void Logger::log(LogLevel level, const std::string& message, const char* file, int line) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!asyncLogger_) {
        return;
    }

    asyncLogger_->append(format(level, message, file, line));
}

std::string Logger::format(LogLevel level, const std::string& message, const char* file, int line) {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto time = system_clock::to_time_t(now);
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif

    std::ostringstream os;
    os << '[' << std::put_time(&tm, "%Y-%m-%d %H:%M:%S")
       << '.' << std::setw(3) << std::setfill('0') << ms.count() << "] "
       << '[' << toString(level) << "] "
       << "[tid=" << std::this_thread::get_id() << "] "
       << message << " (" << file << ':' << line << ")\n";
    return os.str();
}

} // namespace live_server::log
