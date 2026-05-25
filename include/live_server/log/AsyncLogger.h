#pragma once

#include "live_server/log/LogBuffer.h"

#include <condition_variable>
#include <cstddef>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace live_server::log {

class AsyncLogger {
public:
    explicit AsyncLogger(std::string filePath,
                         size_t flushThresholdBytes = 1024 * 1024,
                         int flushIntervalMs = 1000);
    ~AsyncLogger();

    AsyncLogger(const AsyncLogger&) = delete;
    AsyncLogger& operator=(const AsyncLogger&) = delete;

    bool start();
    void stop();
    void append(const std::string& message);

private:
    void threadFunc();
    void flushBuffer(LogBuffer& buffer);

    std::string filePath_;
    size_t flushThresholdBytes_;
    int flushIntervalMs_;

    bool running_{false};
    bool stopping_{false};
    std::mutex mutex_;
    std::condition_variable condition_;
    LogBuffer currentBuffer_;
    LogBuffer flushBuffer_;
    std::ofstream output_;
    std::thread worker_;
};

} // namespace live_server::log
