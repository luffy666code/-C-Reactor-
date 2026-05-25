#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace live_server::base {

// 简单业务线程池：IO 线程只负责投递任务，工作线程负责协议解析和业务处理。
class ThreadPool {
public:
    explicit ThreadPool(size_t threadCount);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void start();
    void stop();
    bool submit(std::function<void()> task);

private:
    void workerLoop();

    size_t threadCount_;
    bool running_{false};
    bool stopping_{false};
    std::mutex mutex_;
    std::condition_variable condition_;
    std::queue<std::function<void()>> tasks_;
    std::vector<std::thread> workers_;
};

} // namespace live_server::base
