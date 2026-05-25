#include "live_server/net/TcpServer.h"

#include "live_server/net/EventLoop.h"

#include "live_server/log/Logger.h"

#include <sys/socket.h>

#include <cerrno>
#include <iostream>
#include <mutex>
#include <utility>

namespace live_server::net {

TcpServer::TcpServer(EventLoop* loop, const InetAddress& listenAddr, std::string name)
    : loop_(loop),
      name_(std::move(name)),
      acceptSocket_(),
      acceptChannel_(std::make_unique<Channel>(loop, acceptSocket_.fd())),
      listenAddr_(listenAddr) {
    acceptSocket_.setReuseAddr(true);
    acceptSocket_.setReusePort(true);
    acceptSocket_.bindAddress(listenAddr_);

    acceptChannel_->setReadCallback([this] { handleNewConnection(); });
}

TcpServer::~TcpServer() {
    if (started_) {
        acceptChannel_->disableAll();
        acceptChannel_->remove();
    }
}

void TcpServer::start() {
    if (started_) {
        return;
    }

    started_ = true;
    acceptSocket_.listen();
    acceptChannel_->enableReading();
    std::cout << name_ << " listening on " << listenAddr_.toIpPort() << '\n';
    LOG_INFO(name_ + " listening on " + listenAddr_.toIpPort());
}

void TcpServer::setConnectionCallback(ConnectionCallback cb) {
    connectionCallback_ = std::move(cb);
}

void TcpServer::setMessageCallback(MessageCallback cb) {
    messageCallback_ = std::move(cb);
}

void TcpServer::setCloseCallback(CloseCallback cb) {
    closeCallback_ = std::move(cb);
}

void TcpServer::handleNewConnection() {
    while (true) {
        InetAddress peerAddr;
        int connFd = acceptSocket_.accept(&peerAddr);
        if (connFd >= 0) {
            sockaddr_in local{};
            socklen_t addrLen = static_cast<socklen_t>(sizeof(local));
            if (::getsockname(connFd, reinterpret_cast<sockaddr*>(&local), &addrLen) < 0) {
                std::cerr << "getsockname failed for fd=" << connFd << '\n';
            }

            InetAddress localAddr(local);
            auto conn = std::make_shared<TcpConnection>(loop_, connFd, localAddr, peerAddr);
            conn->setConnectionCallback(connectionCallback_);
            conn->setMessageCallback(messageCallback_);
            conn->setCloseCallback([this](const TcpConnectionPtr& connection) {
                removeConnection(connection);
            });

            {
                std::lock_guard<std::mutex> lock(connectionsMutex_);
                connections_[connFd] = conn;
            }
            std::cout << "new connection fd=" << connFd << " from " << peerAddr.toIpPort() << '\n';
            LOG_INFO("new connection fd=" + std::to_string(connFd) + " from " + peerAddr.toIpPort());
            conn->connectEstablished();
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "accept failed, errno=" << errno << '\n';
            LOG_ERROR("accept failed errno=" + std::to_string(errno));
            break;
        }
    }
}

void TcpServer::removeConnection(const TcpConnectionPtr& conn) {
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(connectionsMutex_);
        auto iter = connections_.find(conn->fd());
        if (iter != connections_.end() && iter->second == conn) {
            connections_.erase(iter);
            removed = true;
        }
    }

    if (!removed) {
        LOG_WARN("skip duplicate connection close fd=" + std::to_string(conn->fd()));
        return;
    }

    std::cout << "close connection fd=" << conn->fd() << " from " << conn->peerAddress().toIpPort() << '\n';
    LOG_INFO("connection closed fd=" + std::to_string(conn->fd()) + " peer=" + conn->peerAddress().toIpPort());
    if (closeCallback_) {
        closeCallback_(conn);
    }
    conn->connectDestroyed();
}

} // namespace live_server::net
