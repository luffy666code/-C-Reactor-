#include "live_server/base/TimerManager.h"
#include "live_server/net/EventLoop.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/TcpConnection.h"

#include <gtest/gtest.h>

#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <memory>

using live_server::base::TimerClock;
using live_server::base::TimerManager;
using live_server::net::EventLoop;
using live_server::net::InetAddress;
using live_server::net::TcpConnection;
using live_server::net::TcpConnectionPtr;

namespace {

struct TestTimerConnection {
    EventLoop loop;
    int peerFd{-1};
    TcpConnectionPtr conn;

    explicit TestTimerConnection(int fdSeed) {
        int fds[2] = {-1, -1};
        EXPECT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);
        peerFd = fds[1];
        InetAddress addr(11000 + static_cast<uint16_t>(fdSeed), "127.0.0.1");
        conn = std::make_shared<TcpConnection>(&loop, fds[0], addr, addr);
        conn->connectEstablished();
    }

    ~TestTimerConnection() {
        if (conn) {
            conn->connectDestroyed();
        }
        if (peerFd >= 0) {
            ::close(peerFd);
        }
    }
};

} // namespace

TEST(TimerManagerTest, NotExpiredReturnsEmpty) {
    TimerManager manager;
    TestTimerConnection c(1);
    auto now = TimerClock::now();

    manager.addOrUpdate(c.conn->fd(), c.conn, now + std::chrono::seconds(1));
    EXPECT_TRUE(manager.handleExpired(now).empty());
}

TEST(TimerManagerTest, ExpiredReturnsConnection) {
    TimerManager manager;
    TestTimerConnection c(1);
    auto now = TimerClock::now();

    manager.addOrUpdate(c.conn->fd(), c.conn, now);
    auto expired = manager.handleExpired(now);
    ASSERT_EQ(expired.size(), 1U);
    EXPECT_EQ(expired[0]->fd(), c.conn->fd());
}

TEST(TimerManagerTest, LazyDeleteSkipsOldTimerNode) {
    TimerManager manager;
    TestTimerConnection c(1);
    auto now = TimerClock::now();

    manager.addOrUpdate(c.conn->fd(), c.conn, now + std::chrono::seconds(1));
    manager.addOrUpdate(c.conn->fd(), c.conn, now + std::chrono::seconds(5));

    EXPECT_TRUE(manager.handleExpired(now + std::chrono::seconds(2)).empty());
    auto expired = manager.handleExpired(now + std::chrono::seconds(5));
    ASSERT_EQ(expired.size(), 1U);
    EXPECT_EQ(expired[0]->fd(), c.conn->fd());
}

TEST(TimerManagerTest, ExpiredWeakPtrDoesNotCrash) {
    TimerManager manager;
    auto now = TimerClock::now();

    {
        TestTimerConnection c(1);
        manager.addOrUpdate(c.conn->fd(), c.conn, now);
    }

    EXPECT_TRUE(manager.handleExpired(now).empty());
}

TEST(TimerManagerTest, MultipleConnectionsExpireInTimeOrder) {
    TimerManager manager;
    TestTimerConnection c1(1);
    TestTimerConnection c2(2);
    auto now = TimerClock::now();

    manager.addOrUpdate(c2.conn->fd(), c2.conn, now + std::chrono::seconds(2));
    manager.addOrUpdate(c1.conn->fd(), c1.conn, now + std::chrono::seconds(1));

    auto first = manager.handleExpired(now + std::chrono::seconds(1));
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0]->fd(), c1.conn->fd());

    auto second = manager.handleExpired(now + std::chrono::seconds(2));
    ASSERT_EQ(second.size(), 1U);
    EXPECT_EQ(second[0]->fd(), c2.conn->fd());
}

TEST(TimerManagerTest, HandleExpiredOnlyReturnsSnapshotWithoutClosing) {
    TimerManager manager;
    TestTimerConnection c(1);
    auto now = TimerClock::now();

    manager.addOrUpdate(c.conn->fd(), c.conn, now);
    auto expired = manager.handleExpired(now);
    ASSERT_EQ(expired.size(), 1U);
    // TimerManager 只返回快照，关闭连接由外层完成，避免持锁 close。
    EXPECT_TRUE(c.conn->connected());
}
