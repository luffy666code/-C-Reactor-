#include "live_server/net/TcpConnection.h"

#include "live_server/net/EventLoop.h"

#include "live_server/log/Logger.h"

#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <utility>

namespace live_server::net {

namespace {

constexpr size_t kReadBufferSize = 4096;

} // namespace

TcpConnection::TcpConnection(EventLoop* loop, int sockFd, const InetAddress& localAddr, const InetAddress& peerAddr)
    : loop_(loop),
      socket_(sockFd),
      channel_(std::make_unique<Channel>(loop, sockFd)),
      localAddr_(localAddr),
      peerAddr_(peerAddr) {
    channel_->setReadCallback([this] { handleRead(); });
    channel_->setWriteCallback([this] { handleWrite(); });
    channel_->setCloseCallback([this] { handleClose(); });
    channel_->setErrorCallback([this] { handleError(); });
}

TcpConnection::~TcpConnection() = default;

void TcpConnection::connectEstablished() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        setState(State::kConnected);
        channel_->enableReading();
    }

    if (connectionCallback_) {
        connectionCallback_(shared_from_this());
    }
}

void TcpConnection::connectDestroyed() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == State::kConnected) {
            setState(State::kDisconnected);
            channel_->disableAll();
        }
    }
    channel_->remove();
}

void TcpConnection::send(const std::string& message) {
    bool hasError = false;
    {
        // 业务线程池可能并发调用 send，epoll 线程也可能同时处理可写事件。
        // 这里保护 outputBuffer_ 和写事件开关，避免缓冲区竞争。
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != State::kConnected) {
            return;
        }

        if (!channel_->isWriting() && outputBuffer_.empty()) {
            ssize_t n = ::write(socket_.fd(), message.data(), message.size());
            if (n >= 0) {
                if (static_cast<size_t>(n) == message.size()) {
                    return;
                }
                outputBuffer_.append(message.data() + n, message.size() - static_cast<size_t>(n));
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                hasError = true;
            } else {
                outputBuffer_.append(message);
            }
        } else {
            outputBuffer_.append(message);
        }

        if (!hasError && !channel_->isWriting()) {
            channel_->enableWriting();
        }
    }

    if (hasError) {
        handleError();
    }
}

void TcpConnection::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == State::kConnected) {
        setState(State::kDisconnecting);
        if (!channel_->isWriting()) {
            socket_.shutdownWrite();
        }
    }
}

void TcpConnection::forceClose() {
    LOG_WARN("force close connection fd=" + std::to_string(socket_.fd()));
    handleClose();
}

bool TcpConnection::connected() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == State::kConnected;
}

int TcpConnection::fd() const {
    return socket_.fd();
}

const InetAddress& TcpConnection::localAddress() const {
    return localAddr_;
}

const InetAddress& TcpConnection::peerAddress() const {
    return peerAddr_;
}

void TcpConnection::setConnectionCallback(ConnectionCallback cb) {
    connectionCallback_ = std::move(cb);
}

void TcpConnection::setMessageCallback(MessageCallback cb) {
    messageCallback_ = std::move(cb);
}

void TcpConnection::setCloseCallback(CloseCallback cb) {
    closeCallback_ = std::move(cb);
}

void TcpConnection::handleRead() {
    char buf[kReadBufferSize];

    while (true) {
        ssize_t n = ::read(socket_.fd(), buf, sizeof(buf));
        if (n > 0) {
            if (messageCallback_) {
                messageCallback_(shared_from_this(), std::string(buf, static_cast<size_t>(n)));
            }
        } else if (n == 0) {
            handleClose();
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (errno == EINTR) {
                continue;
            }
            handleError();
            return;
        }
    }
}

void TcpConnection::handleWrite() {
    bool hasError = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!channel_->isWriting()) {
            return;
        }

        ssize_t n = ::write(socket_.fd(), outputBuffer_.data(), outputBuffer_.size());
        if (n > 0) {
            outputBuffer_.erase(0, static_cast<size_t>(n));
            if (outputBuffer_.empty()) {
                channel_->disableWriting();
                if (state_ == State::kDisconnecting) {
                    socket_.shutdownWrite();
                }
            }
        } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            hasError = true;
        }
    }

    if (hasError) {
        handleError();
    }
}

void TcpConnection::handleClose() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == State::kDisconnected) {
            return;
        }

        setState(State::kDisconnected);
        channel_->disableAll();
    }

    if (closeCallback_) {
        closeCallback_(shared_from_this());
    }
}

void TcpConnection::handleError() {
    int optval = 0;
    socklen_t optlen = static_cast<socklen_t>(sizeof(optval));
    if (::getsockopt(socket_.fd(), SOL_SOCKET, SO_ERROR, &optval, &optlen) == 0) {
        std::cerr << "TcpConnection error fd=" << socket_.fd() << " error=" << std::strerror(optval) << '\n';
        LOG_ERROR("tcp connection error fd=" + std::to_string(socket_.fd()) + " error=" + std::strerror(optval));
    }
    handleClose();
}

void TcpConnection::setState(State state) {
    state_ = state;
}

} // namespace live_server::net
