#pragma once

#include <mutex>
#include <string>
#include <unordered_map>

namespace live_server::limit {

// 单 IP 连接数限制器。只维护计数，不做 send/close，避免在持锁状态下执行 IO。
class IpConnectionLimiter {
public:
    explicit IpConnectionLimiter(int maxConnectionsPerIp = 20);

    bool onConnect(const std::string& ip);
    void onDisconnect(const std::string& ip);
    int currentCount(const std::string& ip) const;

private:
    int maxConnectionsPerIp_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, int> counts_;
};

} // namespace live_server::limit
