#pragma once

#include "live_server/net/EpollPoller.h"

#include <atomic>
#include <memory>

namespace live_server::net {

class Channel;

// EventLoop is the Reactor loop. V1 runs all IO in one thread.
class EventLoop {
public:
    EventLoop();
    ~EventLoop();

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    void loop();
    void quit();

    void updateChannel(Channel* channel);
    void removeChannel(Channel* channel);

private:
    std::atomic<bool> quit_{false};
    std::unique_ptr<EpollPoller> poller_;
};

} // namespace live_server::net
