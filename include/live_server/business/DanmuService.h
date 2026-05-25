#pragma once

#include "live_server/base/ThreadPool.h"
#include "live_server/base/TimerManager.h"
#include "live_server/business/RoomManager.h"
#include "live_server/cache/RedisClient.h"
#include "live_server/limit/RateLimiter.h"
#include "live_server/net/TcpConnection.h"
#include "live_server/protocol/JsonCodec.h"
#include "live_server/repository/DanmuRepository.h"

#include <chrono>
#include <string>

namespace live_server::business {

// DanmuService 是直播间业务入口：校验协议、更新房间状态、发送 ack 或广播弹幕。
class DanmuService {
public:
    DanmuService(live_server::base::TimerManager* timerManager,
                 live_server::cache::RedisClient* redisClient,
                 live_server::repository::DanmuRepository* danmuRepository,
                 live_server::limit::RateLimiter* rateLimiter,
                 live_server::base::ThreadPool* dbThreadPool,
                 std::chrono::milliseconds heartbeatTimeout);

    void onMessage(const live_server::net::TcpConnectionPtr& conn, const std::string& line);
    void onConnectionClosed(const live_server::net::TcpConnectionPtr& conn);

private:
    void handleJoin(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);
    void handleQuit(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);
    void handleDanmu(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);
    void handleHeartbeat(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);

    static bool requireUid(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);
    static bool requireRoomId(const live_server::net::TcpConnectionPtr& conn, const live_server::protocol::JsonMessage& msg);
    void refreshTimer(const live_server::net::TcpConnectionPtr& conn);
    void addRoomOnlineToRedis(int64_t uid, int64_t roomId);
    void removeRoomOnlineFromRedis(const RoomManager::SessionSnapshot& snapshot);
    void cacheDanmuToRedis(int64_t uid, int64_t roomId, const std::string& packet);
    void persistDanmuAsync(int64_t uid, int64_t roomId, const std::string& content);

    static std::string roomOnlineKey(int64_t roomId);
    static std::string roomUsersKey(int64_t roomId);
    static std::string roomDanmuKey(int64_t roomId);

    RoomManager roomManager_;
    live_server::base::TimerManager* timerManager_;
    live_server::cache::RedisClient* redisClient_;
    live_server::repository::DanmuRepository* danmuRepository_;
    live_server::limit::RateLimiter* rateLimiter_;
    live_server::base::ThreadPool* dbThreadPool_;
    std::chrono::milliseconds heartbeatTimeout_;
};

} // namespace live_server::business
