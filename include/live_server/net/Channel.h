#pragma once

#include <sys/epoll.h>

#include <functional>

namespace live_server::net {

class EventLoop;

// Channel binds one fd to the events and callbacks handled by EventLoop.
// It does not own the fd; Socket/TcpConnection owns the descriptor lifetime.
class Channel {
public:
    using EventCallback = std::function<void()>;

    Channel(EventLoop* loop, int fd);
    ~Channel();

    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    int fd() const;
    uint32_t events() const;
    uint32_t revents() const;
    void setRevents(uint32_t revents);

    bool isNoneEvent() const;
    bool isWriting() const;

    void enableReading();
    void enableWriting();
    void disableWriting();
    void disableAll();
    void remove();

    void handleEvent();

    void setReadCallback(EventCallback cb);
    void setWriteCallback(EventCallback cb);
    void setCloseCallback(EventCallback cb);
    void setErrorCallback(EventCallback cb);

private:
    void update();

    EventLoop* loop_;
    const int fd_;
    uint32_t events_{0};
    uint32_t revents_{0};

    EventCallback readCallback_;
    EventCallback writeCallback_;
    EventCallback closeCallback_;
    EventCallback errorCallback_;
};

} // namespace live_server::net
