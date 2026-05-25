#include "live_server/base/TimerManager.h"

#include "live_server/log/Logger.h"

#include <string>

namespace live_server::base {

void TimerManager::addOrUpdate(int fd,
                               const live_server::net::TcpConnectionPtr& conn,
                               TimerTimePoint expireTime) {
    std::lock_guard<std::mutex> lock(mutex_);

    latestExpireTimes_[fd] = expireTime;
    heap_.push(TimerNode{fd, expireTime, conn});
    LOG_DEBUG("timer add/update fd=" + std::to_string(fd));
}

void TimerManager::remove(int fd) {
    std::lock_guard<std::mutex> lock(mutex_);
    latestExpireTimes_.erase(fd);
    LOG_DEBUG("timer remove fd=" + std::to_string(fd));
}

std::vector<live_server::net::TcpConnectionPtr> TimerManager::handleExpired(TimerTimePoint now) {
    std::vector<live_server::net::TcpConnectionPtr> expiredConnections;

    std::lock_guard<std::mutex> lock(mutex_);
    while (!heap_.empty()) {
        const TimerNode node = heap_.top();
        if (node.expireTime > now) {
            break;
        }
        heap_.pop();

        auto latestIter = latestExpireTimes_.find(node.fd);
        if (latestIter == latestExpireTimes_.end()) {
            continue;
        }

        // 懒删除：如果堆顶节点不是当前 fd 的最新过期时间，说明它已经被更新过。
        if (latestIter->second != node.expireTime) {
            continue;
        }

        latestExpireTimes_.erase(latestIter);
        if (auto conn = node.connection.lock()) {
            expiredConnections.push_back(conn);
            LOG_WARN("timer expired fd=" + std::to_string(node.fd));
        }
    }

    return expiredConnections;
}

} // namespace live_server::base
