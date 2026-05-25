#include "live_server/net/EpollPoller.h"

#include "live_server/net/Channel.h"

#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>

namespace live_server::net {

namespace {

void throwSystemError(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

} // namespace

EpollPoller::EpollPoller()
    : epollFd_(::epoll_create1(EPOLL_CLOEXEC)), events_(kInitEventListSize) {
    if (epollFd_ < 0) {
        throwSystemError("epoll_create1");
    }
}

EpollPoller::~EpollPoller() {
    if (epollFd_ >= 0) {
        ::close(epollFd_);
    }
}

std::vector<Channel*> EpollPoller::poll(int timeoutMs) {
    int numEvents = ::epoll_wait(epollFd_, events_.data(), static_cast<int>(events_.size()), timeoutMs);
    if (numEvents < 0) {
        if (errno == EINTR) {
            return {};
        }
        throwSystemError("epoll_wait");
    }

    std::vector<Channel*> activeChannels;
    activeChannels.reserve(static_cast<size_t>(numEvents));
    for (int i = 0; i < numEvents; ++i) {
        auto* channel = static_cast<Channel*>(events_[i].data.ptr);
        channel->setRevents(events_[i].events);
        activeChannels.push_back(channel);
    }

    if (numEvents == static_cast<int>(events_.size())) {
        events_.resize(events_.size() * 2);
    }

    return activeChannels;
}

void EpollPoller::updateChannel(Channel* channel) {
    const int fd = channel->fd();
    auto it = channels_.find(fd);
    if (it == channels_.end()) {
        channels_[fd] = channel;
        update(EPOLL_CTL_ADD, channel);
    } else if (channel->isNoneEvent()) {
        update(EPOLL_CTL_DEL, channel);
        channels_.erase(it);
    } else {
        update(EPOLL_CTL_MOD, channel);
    }
}

void EpollPoller::removeChannel(Channel* channel) {
    const int fd = channel->fd();
    auto it = channels_.find(fd);
    if (it != channels_.end()) {
        update(EPOLL_CTL_DEL, channel);
        channels_.erase(it);
    }
}

void EpollPoller::update(int operation, Channel* channel) {
    epoll_event event{};
    event.events = channel->events();
    event.data.ptr = channel;

    if (::epoll_ctl(epollFd_, operation, channel->fd(), &event) < 0) {
        throwSystemError("epoll_ctl");
    }
}

} // namespace live_server::net
