#pragma once

#include "live_server/net/Channel.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/Socket.h"
#include "live_server/net/TcpConnection.h"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace live_server::net {

class EventLoop;

// TcpServer owns the listening socket and all active TcpConnection objects.
class TcpServer {
public:
    TcpServer(EventLoop* loop, const InetAddress& listenAddr, std::string name);
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    void start();

    void setConnectionCallback(ConnectionCallback cb);
    void setMessageCallback(MessageCallback cb);
    void setCloseCallback(CloseCallback cb);

private:
    void handleNewConnection();
    void removeConnection(const TcpConnectionPtr& conn);

    EventLoop* loop_;
    std::string name_;
    Socket acceptSocket_;
    std::unique_ptr<Channel> acceptChannel_;
    InetAddress listenAddr_;
    bool started_{false};
    int nextConnId_{1};

    std::unordered_map<int, TcpConnectionPtr> connections_;
    std::mutex connectionsMutex_;
    ConnectionCallback connectionCallback_;
    MessageCallback messageCallback_;
    CloseCallback closeCallback_;
};

} // namespace live_server::net
