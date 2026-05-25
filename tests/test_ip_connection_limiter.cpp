#include "live_server/limit/IpConnectionLimiter.h"

#include <gtest/gtest.h>

#include <thread>
#include <vector>

using live_server::limit::IpConnectionLimiter;

TEST(IpConnectionLimiterTest, AllowsFirstTwentyConnections) {
    IpConnectionLimiter limiter(20);
    for (int i = 0; i < 20; ++i) {
        EXPECT_TRUE(limiter.onConnect("127.0.0.1"));
    }
    EXPECT_EQ(limiter.currentCount("127.0.0.1"), 20);
}

TEST(IpConnectionLimiterTest, RejectsTwentyFirstConnection) {
    IpConnectionLimiter limiter(20);
    for (int i = 0; i < 20; ++i) {
        EXPECT_TRUE(limiter.onConnect("127.0.0.1"));
    }
    EXPECT_FALSE(limiter.onConnect("127.0.0.1"));
}

TEST(IpConnectionLimiterTest, DisconnectAllowsReconnect) {
    IpConnectionLimiter limiter(1);
    EXPECT_TRUE(limiter.onConnect("127.0.0.1"));
    EXPECT_FALSE(limiter.onConnect("127.0.0.1"));
    limiter.onDisconnect("127.0.0.1");
    EXPECT_TRUE(limiter.onConnect("127.0.0.1"));
}

TEST(IpConnectionLimiterTest, RepeatedDisconnectDoesNotGoNegative) {
    IpConnectionLimiter limiter(20);
    limiter.onDisconnect("127.0.0.1");
    limiter.onDisconnect("127.0.0.1");
    EXPECT_EQ(limiter.currentCount("127.0.0.1"), 0);
}

TEST(IpConnectionLimiterTest, DifferentIpsDoNotAffectEachOther) {
    IpConnectionLimiter limiter(1);
    EXPECT_TRUE(limiter.onConnect("127.0.0.1"));
    EXPECT_FALSE(limiter.onConnect("127.0.0.1"));
    EXPECT_TRUE(limiter.onConnect("127.0.0.2"));
}

TEST(IpConnectionLimiterTest, ConcurrentConnectDisconnectDoesNotCrash) {
    IpConnectionLimiter limiter(20);
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < 100; ++j) {
                if (limiter.onConnect("127.0.0.1")) {
                    limiter.onDisconnect("127.0.0.1");
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    EXPECT_GE(limiter.currentCount("127.0.0.1"), 0);
}
