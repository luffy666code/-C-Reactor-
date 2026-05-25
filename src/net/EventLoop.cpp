#include "live_server/net/EventLoop.h"

#include "live_server/net/Channel.h"

namespace live_server::net {

EventLoop::EventLoop() : poller_(std::make_unique<EpollPoller>()) {}

EventLoop::~EventLoop() = default;

void EventLoop::loop() {
    quit_ = false;

    while (!quit_) {
        // V1 uses a timeout so quit() can stop the loop without eventfd wakeup.
        auto activeChannels = poller_->poll(10000);
        for (Channel* channel : activeChannels) {
            channel->handleEvent();
        }
    }
}

void EventLoop::quit() {
    quit_ = true;
}

void EventLoop::updateChannel(Channel* channel) {
    poller_->updateChannel(channel);
}

void EventLoop::removeChannel(Channel* channel) {
    poller_->removeChannel(channel);
}

} // namespace live_server::net
