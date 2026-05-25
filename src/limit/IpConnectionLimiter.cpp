#include "live_server/limit/IpConnectionLimiter.h"

namespace live_server::limit {

IpConnectionLimiter::IpConnectionLimiter(int maxConnectionsPerIp)
    : maxConnectionsPerIp_(maxConnectionsPerIp <= 0 ? 1 : maxConnectionsPerIp) {}

bool IpConnectionLimiter::onConnect(const std::string& ip) {
    std::lock_guard<std::mutex> lock(mutex_);
    int& count = counts_[ip];
    if (count >= maxConnectionsPerIp_) {
        return false;
    }

    ++count;
    return true;
}

void IpConnectionLimiter::onDisconnect(const std::string& ip) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = counts_.find(ip);
    if (it == counts_.end()) {
        return;
    }

    --it->second;
    if (it->second <= 0) {
        counts_.erase(it);
    }
}

int IpConnectionLimiter::currentCount(const std::string& ip) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = counts_.find(ip);
    return it == counts_.end() ? 0 : it->second;
}

} // namespace live_server::limit
