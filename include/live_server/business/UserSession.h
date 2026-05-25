#pragma once

#include "live_server/net/TcpConnection.h"

#include <chrono>
#include <cstdint>

namespace live_server::business {

// 连接级业务状态。业务层只保存 weak_ptr，避免 RoomManager 反向延长
// TcpConnection 生命周期；真正连接生命周期仍由 TcpServer 管理。
struct UserSession {
    int64_t uid{0};
    int64_t roomId{-1};
    live_server::net::TcpConnectionWeakPtr connection;
    std::chrono::steady_clock::time_point lastActiveTime{std::chrono::steady_clock::now()};

    bool hasUser() const {
        return uid > 0;
    }

    bool inRoom() const {
        return roomId >= 0;
    }
};

} // namespace live_server::business
