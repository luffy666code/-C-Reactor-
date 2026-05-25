#include "live_server/limit/RateLimiter.h"

#include <gtest/gtest.h>

#include <atomic>
#include <thread>
#include <vector>

using live_server::limit::RateLimiter;

TEST(RateLimiterTest, AllowsFirstThreeMessagesInOneSecond) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
}

TEST(RateLimiterTest, RejectsFourthMessageInOneSecond) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_FALSE(limiter.checkAndRecord(1001, now));
}

TEST(RateLimiterTest, AllowsAfterOneSecondWindowMoves) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_FALSE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now + std::chrono::milliseconds(1001)));
}

TEST(RateLimiterTest, RejectsOverTwentyMessagesInTenSeconds) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    for (int i = 0; i < 20; ++i) {
        // 每 400ms 一条，不触发 1 秒 3 条限制，但 10 秒内会累计到 20 条。
        EXPECT_TRUE(limiter.checkAndRecord(1001, now + std::chrono::milliseconds(i * 400)));
    }
    EXPECT_FALSE(limiter.checkAndRecord(1001, now + std::chrono::milliseconds(8000)));
}

TEST(RateLimiterTest, DifferentUsersDoNotAffectEachOther) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));
    EXPECT_FALSE(limiter.checkAndRecord(1001, now));
    EXPECT_TRUE(limiter.checkAndRecord(1002, now));
}

TEST(RateLimiterTest, CleansInactiveUsersPeriodically) {
    RateLimiter limiter;
    auto now = RateLimiter::Clock::now();
    EXPECT_TRUE(limiter.checkAndRecord(1001, now));

    limiter.cleanupExpired(now + std::chrono::seconds(11));

    EXPECT_EQ(limiter.trackedUserCount(), 0U);
}

TEST(RateLimiterTest, ConcurrentCallsDoNotCrash) {
    RateLimiter limiter;
    std::atomic<int> passed{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] {
            if (limiter.checkAndRecord(1001)) {
                ++passed;
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    EXPECT_LE(passed.load(), 3);
}
