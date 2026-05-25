#pragma once

#include <sys/epoll.h>

#include <unordered_map>
#include <vector>

namespace live_server::net {

class Channel;

// EpollPoller is the low-level epoll wrapper used by EventLoop.
class EpollPoller {
public:
    EpollPoller();
    ~EpollPoller();

    EpollPoller(const EpollPoller&) = delete;
    EpollPoller& operator=(const EpollPoller&) = delete;

    std::vector<Channel*> poll(int timeoutMs);
    void updateChannel(Channel* channel);
    void removeChannel(Channel* channel);

private:
    static constexpr int kInitEventListSize = 16;

    void update(int operation, Channel* channel);

    int epollFd_{-1};
    std::vector<epoll_event> events_;
    std::unordered_map<int, Channel*> channels_;
};

} // namespace live_server::net
