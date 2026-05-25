#include "live_server/business/RoomManager.h"
#include "live_server/net/EventLoop.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/TcpConnection.h"

#include <gtest/gtest.h>

#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <memory>
#include <vector>

using live_server::business::RoomManager;
using live_server::net::EventLoop;
using live_server::net::InetAddress;
using live_server::net::TcpConnection;
using live_server::net::TcpConnectionPtr;

namespace {

struct TestConnection {
    EventLoop loop;
    int peerFd{-1};
    TcpConnectionPtr conn;

    explicit TestConnection(int fdSeed) {
        int fds[2] = {-1, -1};
        EXPECT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);
        peerFd = fds[1];
        InetAddress addr(10000 + static_cast<uint16_t>(fdSeed), "127.0.0.1");
        conn = std::make_shared<TcpConnection>(&loop, fds[0], addr, addr);
        conn->connectEstablished();
    }

    ~TestConnection() {
        if (conn) {
            conn->connectDestroyed();
        }
        if (peerFd >= 0) {
            ::close(peerFd);
        }
    }
};

} // namespace

TEST(RoomManagerTest, JoinNewRoomSuccess) {
    RoomManager manager;
    TestConnection c(1);

    auto result = manager.joinRoom(c.conn, 1001, 888);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_TRUE(result.joinedNewRoom);
    EXPECT_FALSE(result.oldSession.valid);
    EXPECT_EQ(manager.roomSize(888), 1U);
    EXPECT_TRUE(manager.hasSession(c.conn->fd()));
}

TEST(RoomManagerTest, RepeatedJoinSameRoomDoesNotCreateOldSnapshot) {
    RoomManager manager;
    TestConnection c(1);

    ASSERT_TRUE(manager.joinRoom(c.conn, 1001, 888).ok);
    auto result = manager.joinRoom(c.conn, 1001, 888);

    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_FALSE(result.joinedNewRoom);
    EXPECT_FALSE(result.oldSession.valid);
    EXPECT_EQ(manager.roomSize(888), 1U);
}

TEST(RoomManagerTest, SwitchRoomReturnsOldSnapshot) {
    RoomManager manager;
    TestConnection c(1);

    ASSERT_TRUE(manager.joinRoom(c.conn, 1001, 888).ok);
    auto result = manager.joinRoom(c.conn, 1001, 999);

    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_TRUE(result.oldSession.valid);
    EXPECT_EQ(result.oldSession.uid, 1001);
    EXPECT_EQ(result.oldSession.room_id, 888);
    EXPECT_EQ(manager.roomSize(888), 0U);
    EXPECT_EQ(manager.roomSize(999), 1U);
}

TEST(RoomManagerTest, QuitSuccessReturnsSnapshot) {
    RoomManager manager;
    TestConnection c(1);

    ASSERT_TRUE(manager.joinRoom(c.conn, 1001, 888).ok);
    auto result = manager.quitRoom(c.conn, 1001, 888);

    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_TRUE(result.removedSession.valid);
    EXPECT_EQ(result.removedSession.uid, 1001);
    EXPECT_EQ(result.removedSession.room_id, 888);
    EXPECT_EQ(manager.roomSize(888), 0U);
}

TEST(RoomManagerTest, QuitWrongRoomFails) {
    RoomManager manager;
    TestConnection c(1);

    ASSERT_TRUE(manager.joinRoom(c.conn, 1001, 888).ok);
    auto result = manager.quitRoom(c.conn, 1001, 999);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(manager.roomSize(888), 1U);
}

TEST(RoomManagerTest, RemoveConnectionReturnsSnapshotAndCleansRoom) {
    RoomManager manager;
    TestConnection c(1);

    ASSERT_TRUE(manager.joinRoom(c.conn, 1001, 888).ok);
    auto snapshot = manager.removeConnection(c.conn);

    ASSERT_TRUE(snapshot.valid);
    EXPECT_EQ(snapshot.uid, 1001);
    EXPECT_EQ(snapshot.room_id, 888);
    EXPECT_FALSE(manager.hasSession(c.conn->fd()));
    EXPECT_EQ(manager.roomSize(888), 0U);
}

TEST(RoomManagerTest, QuitWithoutJoinFails) {
    RoomManager manager;
    TestConnection c(1);

    auto result = manager.quitRoom(c.conn, 1001, 888);
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.removedSession.valid);
}
