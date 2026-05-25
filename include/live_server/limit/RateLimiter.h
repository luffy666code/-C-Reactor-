#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <unordered_map>

namespace live_server::limit {

// 单用户弹幕滑动窗口限流器。
// 当前策略：同一 uid 1 秒最多 3 条，10 秒最多 20 条。
class RateLimiter {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    bool checkAndRecord(int64_t uid);
    bool checkAndRecord(int64_t uid, TimePoint now);
    void cleanupExpired(TimePoint now);
    size_t trackedUserCount() const;

private:
    static constexpr size_t kMaxOneSecondMessages = 3;
    static constexpr size_t kMaxTenSecondMessages = 20;
    static constexpr size_t kCleanupInterval = 1024;
    static constexpr auto kOneSecondWindow = std::chrono::seconds(1);
    static constexpr auto kTenSecondWindow = std::chrono::seconds(10);

    mutable std::mutex mutex_;
    size_t checkCount_{0};
    std::unordered_map<int64_t, std::deque<TimePoint>> userWindows_;
};

} // namespace live_server::limit
