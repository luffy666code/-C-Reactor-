#include "live_server/log/AsyncLogger.h"

#include <chrono>
#include <filesystem>
#include <utility>

namespace live_server::log {

AsyncLogger::AsyncLogger(std::string filePath, size_t flushThresholdBytes, int flushIntervalMs)
    : filePath_(std::move(filePath)),
      flushThresholdBytes_(flushThresholdBytes),
      flushIntervalMs_(flushIntervalMs) {}

AsyncLogger::~AsyncLogger() {
    stop();
}

bool AsyncLogger::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) {
        return true;
    }

    try {
        auto parent = std::filesystem::path(filePath_).parent_path();
        if (!parent.empty()) {
            std::filesystem::create_directories(parent);
        }
        output_.open(filePath_, std::ios::out | std::ios::app);
    } catch (...) {
        return false;
    }

    if (!output_.is_open()) {
        return false;
    }

    running_ = true;
    stopping_ = false;
    worker_ = std::thread([this] { threadFunc(); });
    return true;
}

void AsyncLogger::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        stopping_ = true;
    }

    condition_.notify_one();
    if (worker_.joinable()) {
        worker_.join();
    }

    if (output_.is_open()) {
        output_.flush();
        output_.close();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
    stopping_ = false;
}

void AsyncLogger::append(const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_ || stopping_) {
        return;
    }

    currentBuffer_.append(message);
    if (currentBuffer_.size() >= flushThresholdBytes_) {
        condition_.notify_one();
    }
}

void AsyncLogger::threadFunc() {
    while (true) {
        bool shouldStop = false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait_for(lock, std::chrono::milliseconds(flushIntervalMs_), [this] {
                return stopping_ || currentBuffer_.size() >= flushThresholdBytes_;
            });

            if (currentBuffer_.empty() && !stopping_) {
                continue;
            }

            // 双缓冲交换：持锁时间只覆盖内存 swap，不在锁内写磁盘。
            currentBuffer_.data().swap(flushBuffer_.data());
            shouldStop = stopping_;
        }

        flushBuffer(flushBuffer_);

        if (shouldStop) {
            break;
        }
    }
}

void AsyncLogger::flushBuffer(LogBuffer& buffer) {
    if (buffer.empty() || !output_.is_open()) {
        buffer.clear();
        return;
    }

    output_ << buffer.data();
    output_.flush();
    buffer.clear();
}

} // namespace live_server::log
