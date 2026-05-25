#include "live_server/business/DanmuService.h"

#include "live_server/log/Logger.h"

#include <cstddef>
#include <iostream>
#include <string>

namespace {

constexpr size_t kMaxDanmuContentSize = 512;

} // namespace

namespace live_server::business {

using live_server::net::TcpConnectionPtr;
using live_server::protocol::JsonCodec;
using live_server::protocol::JsonMessage;

DanmuService::DanmuService(live_server::base::TimerManager* timerManager,
                           live_server::cache::RedisClient* redisClient,
                           live_server::repository::DanmuRepository* danmuRepository,
                           live_server::limit::RateLimiter* rateLimiter,
                           live_server::base::ThreadPool* dbThreadPool,
                           std::chrono::milliseconds heartbeatTimeout)
    : timerManager_(timerManager),
      redisClient_(redisClient),
      danmuRepository_(danmuRepository),
      rateLimiter_(rateLimiter),
      dbThreadPool_(dbThreadPool),
      heartbeatTimeout_(heartbeatTimeout) {}

void DanmuService::onMessage(const TcpConnectionPtr& conn, const std::string& line) {
    auto parsed = JsonCodec::parse(line);
    if (!parsed.ok) {
        LOG_WARN("json parse error fd=" + std::to_string(conn->fd()) + " error=" + parsed.error);
        conn->send(JsonCodec::makeError(400, parsed.error));
        return;
    }

    const JsonMessage& msg = parsed.message;
    if (msg.type == "join") {
        handleJoin(conn, msg);
    } else if (msg.type == "quit") {
        handleQuit(conn, msg);
    } else if (msg.type == "danmu") {
        handleDanmu(conn, msg);
    } else if (msg.type == "heartbeat") {
        handleHeartbeat(conn, msg);
    } else {
        LOG_WARN("unknown message type fd=" + std::to_string(conn->fd()) + " type=" + msg.type);
        conn->send(JsonCodec::makeError(400, "unknown message type"));
    }
}

void DanmuService::onConnectionClosed(const TcpConnectionPtr& conn) {
    auto removed = roomManager_.removeConnection(conn);
    removeRoomOnlineFromRedis(removed);
    if (timerManager_ != nullptr) {
        timerManager_->remove(conn->fd());
    }
    LOG_INFO("connection cleanup fd=" + std::to_string(conn->fd()));
}

void DanmuService::handleJoin(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!requireUid(conn, msg) || !requireRoomId(conn, msg)) {
        return;
    }

    auto result = roomManager_.joinRoom(conn, msg.uid, msg.roomId);
    if (!result.ok) {
        LOG_WARN("join failed fd=" + std::to_string(conn->fd()) + " error=" + result.message);
        conn->send(JsonCodec::makeError(400, result.message));
        return;
    }

    // Redis 是缓存统计层，只在内存房间状态变更成功后更新；失败不回滚内存状态。
    removeRoomOnlineFromRedis(result.oldSession);
    if (result.joinedNewRoom) {
        addRoomOnlineToRedis(msg.uid, msg.roomId);
    }

    std::cout << "uid=" << msg.uid << " join room=" << msg.roomId << " fd=" << conn->fd() << '\n';
    LOG_INFO("join success uid=" + std::to_string(msg.uid) + " room_id=" + std::to_string(msg.roomId) +
             " fd=" + std::to_string(conn->fd()));
    refreshTimer(conn);
    conn->send(JsonCodec::makeRoomAck("join_ack", 0, msg.roomId));
}

void DanmuService::handleQuit(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!requireUid(conn, msg) || !requireRoomId(conn, msg)) {
        return;
    }

    auto result = roomManager_.quitRoom(conn, msg.uid, msg.roomId);
    if (!result.ok) {
        LOG_WARN("quit failed fd=" + std::to_string(conn->fd()) + " error=" + result.message);
        conn->send(JsonCodec::makeError(400, result.message));
        return;
    }

    removeRoomOnlineFromRedis(result.removedSession);

    std::cout << "uid=" << msg.uid << " quit room=" << msg.roomId << " fd=" << conn->fd() << '\n';
    LOG_INFO("quit success uid=" + std::to_string(msg.uid) + " room_id=" + std::to_string(msg.roomId) +
             " fd=" + std::to_string(conn->fd()));
    refreshTimer(conn);
    conn->send(JsonCodec::makeRoomAck("quit_ack", 0, msg.roomId));
}

void DanmuService::handleDanmu(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!requireUid(conn, msg) || !requireRoomId(conn, msg)) {
        return;
    }
    if (!msg.hasContent) {
        conn->send(JsonCodec::makeError(400, "missing content"));
        return;
    }
    if (msg.content.size() > kMaxDanmuContentSize) {
        LOG_WARN("danmu rejected content too long fd=" + std::to_string(conn->fd()) +
                 " size=" + std::to_string(msg.content.size()));
        conn->send(JsonCodec::makeError(400, "content too long"));
        return;
    }

    auto permission = roomManager_.checkDanmuPermission(conn, msg.uid, msg.roomId);
    if (!permission.ok) {
        LOG_WARN("danmu rejected fd=" + std::to_string(conn->fd()) + " error=" + permission.message);
        conn->send(JsonCodec::makeError(400, permission.message));
        return;
    }

    if (rateLimiter_ != nullptr && !rateLimiter_->checkAndRecord(msg.uid)) {
        // 限流失败只拒绝当前弹幕；不能广播，也不能写 Redis/MySQL。
        LOG_WARN("danmu rate limited uid=" + std::to_string(msg.uid) +
                 " room_id=" + std::to_string(msg.roomId) +
                 " fd=" + std::to_string(conn->fd()));
        conn->send(JsonCodec::makeError(429, "too many danmu messages"));
        return;
    }

    std::string packet = JsonCodec::makeDanmu(msg.uid, msg.roomId, msg.content);
    refreshTimer(conn);
    // 先获取连接快照，RoomManager 内部已释放 mutex；后续 send 不持有业务锁。
    auto targets = roomManager_.getRoomConnections(msg.roomId);
    for (const auto& target : targets) {
        target->send(packet);
    }
    cacheDanmuToRedis(msg.uid, msg.roomId, packet);
    persistDanmuAsync(msg.uid, msg.roomId, msg.content);

    std::cout << "broadcast danmu uid=" << msg.uid << " room=" << msg.roomId
              << " targets=" << targets.size() << '\n';
    LOG_INFO("danmu broadcast uid=" + std::to_string(msg.uid) + " room_id=" + std::to_string(msg.roomId) +
             " targets=" + std::to_string(targets.size()));
}

void DanmuService::handleHeartbeat(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!requireUid(conn, msg)) {
        return;
    }

    auto result = roomManager_.heartbeat(conn, msg.uid);
    if (!result.ok) {
        LOG_WARN("heartbeat failed fd=" + std::to_string(conn->fd()) + " error=" + result.message);
        conn->send(JsonCodec::makeError(400, result.message));
        return;
    }

    refreshTimer(conn);
    LOG_DEBUG("heartbeat received uid=" + std::to_string(msg.uid) + " fd=" + std::to_string(conn->fd()));
    conn->send(JsonCodec::makeAck("heartbeat_ack", 0));
}

bool DanmuService::requireUid(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!msg.hasUid || msg.uid <= 0) {
        conn->send(JsonCodec::makeError(400, "missing or invalid uid"));
        return false;
    }
    return true;
}

bool DanmuService::requireRoomId(const TcpConnectionPtr& conn, const JsonMessage& msg) {
    if (!msg.hasRoomId || msg.roomId <= 0) {
        conn->send(JsonCodec::makeError(400, "missing or invalid room_id"));
        return false;
    }
    return true;
}

void DanmuService::refreshTimer(const TcpConnectionPtr& conn) {
    if (timerManager_ == nullptr || !conn->connected()) {
        return;
    }

    // 收到合法业务消息说明连接仍活跃，刷新小根堆中过期时间。
    timerManager_->addOrUpdate(conn->fd(), conn, live_server::base::TimerClock::now() + heartbeatTimeout_);
}

void DanmuService::addRoomOnlineToRedis(int64_t uid, int64_t roomId) {
    if (redisClient_ == nullptr) {
        return;
    }

    const std::string uidText = std::to_string(uid);
    const std::string roomText = std::to_string(roomId);
    redisClient_->incr(roomOnlineKey(roomId));
    redisClient_->sadd(roomUsersKey(roomId), uidText);
    redisClient_->zincrby("room:rank:hot", 1.0, roomText);
}

void DanmuService::removeRoomOnlineFromRedis(const RoomManager::SessionSnapshot& snapshot) {
    if (redisClient_ == nullptr || !snapshot.valid) {
        return;
    }

    const std::string onlineKey = roomOnlineKey(snapshot.room_id);
    long long online = 0;
    if (redisClient_->decr(onlineKey, &online) && online < 0) {
        // V2 简化策略：DECR 后发现负数就 SET 回 0，避免缓存统计出现负值。
        redisClient_->setInt(onlineKey, 0);
    }
    redisClient_->srem(roomUsersKey(snapshot.room_id), std::to_string(snapshot.uid));
}

void DanmuService::cacheDanmuToRedis(int64_t uid, int64_t roomId, const std::string& packet) {
    if (redisClient_ == nullptr) {
        return;
    }

    redisClient_->lpush(roomDanmuKey(roomId), packet);
    redisClient_->ltrim(roomDanmuKey(roomId), 0, 99);
    redisClient_->zincrby("room:rank:hot", 1.0, std::to_string(roomId));
    LOG_DEBUG("redis cache danmu uid=" + std::to_string(uid) + " room_id=" + std::to_string(roomId));
}

void DanmuService::persistDanmuAsync(int64_t uid, int64_t roomId, const std::string& content) {
    if (danmuRepository_ == nullptr || dbThreadPool_ == nullptr) {
        return;
    }

    // MySQL 写入可能阻塞，必须投递到线程池异步执行，不能影响弹幕广播主流程。
    bool submitted = dbThreadPool_->submit([repository = danmuRepository_, uid, roomId, content] {
        if (!repository->insertDanmu(roomId, uid, content)) {
            LOG_ERROR("persist danmu failed room_id=" + std::to_string(roomId) +
                      " uid=" + std::to_string(uid));
        }
    });
    if (!submitted) {
        LOG_ERROR("submit mysql persist task failed room_id=" + std::to_string(roomId) +
                  " uid=" + std::to_string(uid));
    }
}

std::string DanmuService::roomOnlineKey(int64_t roomId) {
    return "room:online:" + std::to_string(roomId);
}

std::string DanmuService::roomUsersKey(int64_t roomId) {
    return "room:users:" + std::to_string(roomId);
}

std::string DanmuService::roomDanmuKey(int64_t roomId) {
    return "room:danmu:" + std::to_string(roomId);
}

} // namespace live_server::business
