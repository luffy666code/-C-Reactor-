#pragma once

#include "live_server/net/TcpConnection.h"

#include <chrono>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <vector>

namespace live_server::base {

using TimerClock = std::chrono::steady_clock;
using TimerTimePoint = TimerClock::time_point;

struct TimerNode {
    int fd{-1};
    TimerTimePoint expireTime;
    live_server::net::TcpConnectionWeakPtr connection;
};

struct TimerNodeCompare {
    bool operator()(const TimerNode& lhs, const TimerNode& rhs) const {
        return lhs.expireTime > rhs.expireTime;
    }
};

// 小根堆定时器。更新定时器时只追加新节点，不从堆中删除旧节点；
// handleExpired 碰到旧节点时通过 latestExpireTimes_ 判断并跳过。
class TimerManager {
public:
    void addOrUpdate(int fd, const live_server::net::TcpConnectionPtr& conn, TimerTimePoint expireTime);
    void remove(int fd);
    std::vector<live_server::net::TcpConnectionPtr> handleExpired(TimerTimePoint now);

private:
    std::mutex mutex_;
    std::priority_queue<TimerNode, std::vector<TimerNode>, TimerNodeCompare> heap_;
    std::unordered_map<int, TimerTimePoint> latestExpireTimes_;
};

} // namespace live_server::base
