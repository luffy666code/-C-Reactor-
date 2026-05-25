#pragma once

#include "live_server/business/Room.h"
#include "live_server/business/UserSession.h"
#include "live_server/net/TcpConnection.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace live_server::business {

class RoomManager {
public:
    struct Result {
        bool ok{false};
        std::string message;
    };

    struct SessionSnapshot {
        bool valid{false};
        int fd{-1};
        int64_t uid{0};
        int64_t room_id{-1};
    };

    struct JoinResult {
        bool ok{false};
        std::string message;
        bool joinedNewRoom{false};
        SessionSnapshot oldSession;
    };

    struct QuitResult {
        bool ok{false};
        std::string message;
        SessionSnapshot removedSession;
    };

    JoinResult joinRoom(const live_server::net::TcpConnectionPtr& conn, int64_t uid, int64_t roomId);
    QuitResult quitRoom(const live_server::net::TcpConnectionPtr& conn, int64_t uid, int64_t roomId);
    Result heartbeat(const live_server::net::TcpConnectionPtr& conn, int64_t uid);
    Result checkDanmuPermission(const live_server::net::TcpConnectionPtr& conn, int64_t uid, int64_t roomId);

    // 返回可发送的连接快照。调用方拿到快照后再 send，避免持锁执行 IO。
    std::vector<live_server::net::TcpConnectionPtr> getRoomConnections(int64_t roomId);
    SessionSnapshot removeConnection(const live_server::net::TcpConnectionPtr& conn);
    SessionSnapshot getSessionSnapshot(const live_server::net::TcpConnectionPtr& conn);
    size_t roomSize(int64_t roomId) const;
    bool hasSession(int fd) const;

private:
    static SessionSnapshot makeSnapshotLocked(int fd, const UserSession& session);
    UserSession& getOrCreateSessionLocked(const live_server::net::TcpConnectionPtr& conn);
    void removeFromRoomLocked(int fd, int64_t roomId);

    mutable std::mutex mutex_;
    std::unordered_map<int64_t, Room> rooms_;
    std::unordered_map<int, UserSession> sessions_;
};

} // namespace live_server::business
