#include "live_server/business/RoomManager.h"

#include "live_server/log/Logger.h"

#include <chrono>
#include <string>
#include <utility>

namespace live_server::business {

RoomManager::JoinResult RoomManager::joinRoom(const live_server::net::TcpConnectionPtr& conn,
                                              int64_t uid,
                                              int64_t roomId) {
    if (!conn->connected()) {
        return {false, "connection already closed", false, {}};
    }
    std::lock_guard<std::mutex> lock(mutex_);

    UserSession& session = getOrCreateSessionLocked(conn);
    if (session.hasUser() && session.uid != uid) {
        return {false, "uid does not match current connection", false, {}};
    }

    JoinResult result;
    result.ok = true;

    if (session.inRoom() && session.roomId == roomId) {
        session.uid = uid;
        session.connection = conn;
        session.lastActiveTime = std::chrono::steady_clock::now();
        LOG_DEBUG("room manager repeated join fd=" + std::to_string(conn->fd()) + " uid=" + std::to_string(uid) +
                  " room_id=" + std::to_string(roomId));
        return result;
    }

    // 同一连接 V1 只能在一个房间；切换房间时返回旧房间快照，供上层扣减 Redis。
    if (session.inRoom()) {
        result.oldSession = makeSnapshotLocked(conn->fd(), session);
        removeFromRoomLocked(conn->fd(), session.roomId);
    }

    session.uid = uid;
    session.roomId = roomId;
    session.connection = conn;
    session.lastActiveTime = std::chrono::steady_clock::now();

    auto iter = rooms_.find(roomId);
    if (iter == rooms_.end()) {
        iter = rooms_.emplace(roomId, Room(roomId)).first;
    }
    iter->second.join(conn->fd());
    result.joinedNewRoom = true;
    LOG_DEBUG("room manager join fd=" + std::to_string(conn->fd()) + " uid=" + std::to_string(uid) +
              " room_id=" + std::to_string(roomId));

    return result;
}

RoomManager::QuitResult RoomManager::quitRoom(const live_server::net::TcpConnectionPtr& conn,
                                              int64_t uid,
                                              int64_t roomId) {
    if (!conn->connected()) {
        return {false, "connection already closed", {}};
    }
    std::lock_guard<std::mutex> lock(mutex_);

    auto iter = sessions_.find(conn->fd());
    if (iter == sessions_.end() || !iter->second.inRoom()) {
        return {false, "connection has not joined a room", {}};
    }
    if (iter->second.uid != uid) {
        return {false, "uid does not match current connection", {}};
    }
    if (iter->second.roomId != roomId) {
        return {false, "room_id does not match current connection", {}};
    }

    QuitResult result;
    result.ok = true;
    result.removedSession = makeSnapshotLocked(conn->fd(), iter->second);

    removeFromRoomLocked(conn->fd(), roomId);
    iter->second.roomId = -1;
    iter->second.lastActiveTime = std::chrono::steady_clock::now();
    LOG_DEBUG("room manager quit fd=" + std::to_string(conn->fd()) + " uid=" + std::to_string(uid) +
              " room_id=" + std::to_string(roomId));
    return result;
}

RoomManager::Result RoomManager::heartbeat(const live_server::net::TcpConnectionPtr& conn, int64_t uid) {
    if (!conn->connected()) {
        return {false, "connection already closed"};
    }
    std::lock_guard<std::mutex> lock(mutex_);

    UserSession& session = getOrCreateSessionLocked(conn);
    if (session.hasUser() && session.uid != uid) {
        return {false, "uid does not match current connection"};
    }

    session.uid = uid;
    session.connection = conn;
    session.lastActiveTime = std::chrono::steady_clock::now();
    LOG_DEBUG("room manager heartbeat fd=" + std::to_string(conn->fd()) + " uid=" + std::to_string(uid));
    return {true, ""};
}

RoomManager::Result RoomManager::checkDanmuPermission(const live_server::net::TcpConnectionPtr& conn,
                                                       int64_t uid,
                                                       int64_t roomId) {
    if (!conn->connected()) {
        return {false, "connection already closed"};
    }
    std::lock_guard<std::mutex> lock(mutex_);

    auto iter = sessions_.find(conn->fd());
    if (iter == sessions_.end() || !iter->second.inRoom()) {
        return {false, "send danmu before joining room"};
    }
    if (iter->second.uid != uid) {
        return {false, "uid does not match current connection"};
    }
    if (iter->second.roomId != roomId) {
        return {false, "room_id does not match current connection"};
    }

    auto roomIter = rooms_.find(roomId);
    if (roomIter == rooms_.end() || !roomIter->second.contains(conn->fd())) {
        return {false, "room membership not found"};
    }

    iter->second.lastActiveTime = std::chrono::steady_clock::now();
    return {true, ""};
}

std::vector<live_server::net::TcpConnectionPtr> RoomManager::getRoomConnections(int64_t roomId) {
    std::lock_guard<std::mutex> lock(mutex_);

    // 只在锁内生成 shared_ptr 快照，不在锁内调用 TcpConnection::send。
    // 这样可以避免慢连接写缓冲或未来跨线程发送时阻塞整个房间状态表。
    std::vector<live_server::net::TcpConnectionPtr> result;
    auto roomIter = rooms_.find(roomId);
    if (roomIter == rooms_.end()) {
        return result;
    }

    for (int fd : roomIter->second.members()) {
        auto sessionIter = sessions_.find(fd);
        if (sessionIter != sessions_.end()) {
            // 在锁内只把 weak_ptr 提升为 shared_ptr 快照；调用 send 在锁外完成。
            if (auto conn = sessionIter->second.connection.lock()) {
                result.push_back(conn);
            }
        }
    }
    return result;
}

RoomManager::SessionSnapshot RoomManager::removeConnection(const live_server::net::TcpConnectionPtr& conn) {
    std::lock_guard<std::mutex> lock(mutex_);

    // fd 可能被操作系统复用，所以连接关闭时必须立即删除 session，
    // 避免新连接拿到同一个 fd 后继承旧 uid/room_id。
    auto iter = sessions_.find(conn->fd());
    if (iter == sessions_.end()) {
        return {};
    }

    SessionSnapshot snapshot;
    if (iter->second.inRoom()) {
        snapshot = makeSnapshotLocked(conn->fd(), iter->second);
    }

    if (iter->second.inRoom()) {
        removeFromRoomLocked(conn->fd(), iter->second.roomId);
    }
    sessions_.erase(iter);
    LOG_DEBUG("room manager remove connection fd=" + std::to_string(conn->fd()));
    return snapshot;
}

RoomManager::SessionSnapshot RoomManager::getSessionSnapshot(const live_server::net::TcpConnectionPtr& conn) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto iter = sessions_.find(conn->fd());
    if (iter == sessions_.end() || !iter->second.inRoom()) {
        return {};
    }
    return makeSnapshotLocked(conn->fd(), iter->second);
}

size_t RoomManager::roomSize(int64_t roomId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto iter = rooms_.find(roomId);
    if (iter == rooms_.end()) {
        return 0;
    }
    return iter->second.members().size();
}

bool RoomManager::hasSession(int fd) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sessions_.find(fd) != sessions_.end();
}

RoomManager::SessionSnapshot RoomManager::makeSnapshotLocked(int fd, const UserSession& session) {
    if (!session.inRoom()) {
        return {};
    }
    SessionSnapshot snapshot;
    snapshot.valid = true;
    snapshot.fd = fd;
    snapshot.uid = session.uid;
    snapshot.room_id = session.roomId;
    return snapshot;
}

UserSession& RoomManager::getOrCreateSessionLocked(const live_server::net::TcpConnectionPtr& conn) {
    auto iter = sessions_.find(conn->fd());
    if (iter == sessions_.end()) {
        UserSession session;
        session.connection = conn;
        iter = sessions_.emplace(conn->fd(), std::move(session)).first;
    }
    return iter->second;
}

void RoomManager::removeFromRoomLocked(int fd, int64_t roomId) {
    auto roomIter = rooms_.find(roomId);
    if (roomIter == rooms_.end()) {
        return;
    }

    roomIter->second.quit(fd);
    if (roomIter->second.empty()) {
        rooms_.erase(roomIter);
    }
}

} // namespace live_server::business
