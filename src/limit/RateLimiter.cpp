#include "live_server/limit/RateLimiter.h"

namespace live_server::limit {

bool RateLimiter::checkAndRecord(int64_t uid) {
    return checkAndRecord(uid, Clock::now());
}

bool RateLimiter::checkAndRecord(int64_t uid, TimePoint now) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++checkCount_;
    if (checkCount_ % kCleanupInterval == 0) {
        for (auto it = userWindows_.begin(); it != userWindows_.end();) {
            auto& window = it->second;
            while (!window.empty() && now - window.front() >= kTenSecondWindow) {
                window.pop_front();
            }

            if (window.empty()) {
                it = userWindows_.erase(it);
            } else {
                ++it;
            }
        }
    }

    auto& window = userWindows_[uid];

    // 只保留 10 秒窗口内的数据，避免单个 uid 的时间戳无限增长。
    while (!window.empty() && now - window.front() >= kTenSecondWindow) {
        window.pop_front();
    }

    size_t oneSecondCount = 0;
    for (auto it = window.rbegin(); it != window.rend(); ++it) {
        if (now - *it >= kOneSecondWindow) {
            break;
        }
        ++oneSecondCount;
    }

    if (oneSecondCount >= kMaxOneSecondMessages || window.size() >= kMaxTenSecondMessages) {
        return false;
    }

    window.push_back(now);
    return true;
}

void RateLimiter::cleanupExpired(TimePoint now) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = userWindows_.begin(); it != userWindows_.end();) {
        auto& window = it->second;
        while (!window.empty() && now - window.front() >= kTenSecondWindow) {
            window.pop_front();
        }

        if (window.empty()) {
            it = userWindows_.erase(it);
        } else {
            ++it;
        }
    }
}

size_t RateLimiter::trackedUserCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return userWindows_.size();
}

} // namespace live_server::limit
