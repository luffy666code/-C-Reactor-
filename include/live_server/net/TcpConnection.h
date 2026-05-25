#pragma once

#include "live_server/net/Channel.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/Socket.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace live_server::net {

class EventLoop;
class TcpConnection;

using TcpConnectionPtr = std::shared_ptr<TcpConnection>;
using TcpConnectionWeakPtr = std::weak_ptr<TcpConnection>;
using ConnectionCallback = std::function<void(const TcpConnectionPtr&)>;
using MessageCallback = std::function<void(const TcpConnectionPtr&, const std::string&)>;
using CloseCallback = std::function<void(const TcpConnectionPtr&)>;

// TcpConnection owns one connected socket and its Channel.
// V1 keeps a simple string output buffer for partial non-blocking writes.
class TcpConnection : public std::enable_shared_from_this<TcpConnection> {
public:
    TcpConnection(EventLoop* loop, int sockFd, const InetAddress& localAddr, const InetAddress& peerAddr);
    ~TcpConnection();

    TcpConnection(const TcpConnection&) = delete;
    TcpConnection& operator=(const TcpConnection&) = delete;

    void connectEstablished();
    void connectDestroyed();

    void send(const std::string& message);
    void shutdown();
    void forceClose();
    bool connected() const;

    int fd() const;
    const InetAddress& localAddress() const;
    const InetAddress& peerAddress() const;

    void setConnectionCallback(ConnectionCallback cb);
    void setMessageCallback(MessageCallback cb);
    void setCloseCallback(CloseCallback cb);

private:
    enum class State {
        kConnecting,
        kConnected,
        kDisconnecting,
        kDisconnected
    };

    void handleRead();
    void handleWrite();
    void handleClose();
    void handleError();
    void setState(State state);

    EventLoop* loop_;
    State state_{State::kConnecting};
    Socket socket_;
    std::unique_ptr<Channel> channel_;
    InetAddress localAddr_;
    InetAddress peerAddr_;
    std::string outputBuffer_;
    mutable std::mutex mutex_;

    ConnectionCallback connectionCallback_;
    MessageCallback messageCallback_;
    CloseCallback closeCallback_;
};

} // namespace live_server::net
