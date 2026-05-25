#include "live_server/base/ThreadPool.h"

#include "live_server/log/Logger.h"

#include <string>
#include <utility>

namespace live_server::base {

ThreadPool::ThreadPool(size_t threadCount) : threadCount_(threadCount == 0 ? 1 : threadCount) {}

ThreadPool::~ThreadPool() {
    stop();
}

void ThreadPool::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) {
        return;
    }

    running_ = true;
    stopping_ = false;
    workers_.reserve(threadCount_);
    for (size_t i = 0; i < threadCount_; ++i) {
        workers_.emplace_back([this] { workerLoop(); });
    }
    LOG_INFO("thread pool started, threads=" + std::to_string(threadCount_));
}

void ThreadPool::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        // stop 后不再接收新任务；队列中已提交的任务会被工作线程执行完。
        stopping_ = true;
    }

    condition_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    workers_.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = false;
        stopping_ = false;
    }
    LOG_INFO("thread pool stopped");
}

bool ThreadPool::submit(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) {
            return false;
        }
        tasks_.push(std::move(task));
    }

    condition_.notify_one();
    return true;
}

void ThreadPool::workerLoop() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this] {
                return stopping_ || !tasks_.empty();
            });

            if (stopping_ && tasks_.empty()) {
                return;
            }

            task = std::move(tasks_.front());
            tasks_.pop();
        }

        task();
    }
}

} // namespace live_server::base
