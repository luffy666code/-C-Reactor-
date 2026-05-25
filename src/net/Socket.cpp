#include "live_server/net/Socket.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <system_error>

namespace live_server::net {

namespace {

void throwSystemError(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

} // namespace

int createNonBlockingSocket() {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) {
        throwSystemError("socket");
    }
    return fd;
}

void setNonBlocking(int fd, bool on) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        throwSystemError("fcntl F_GETFL");
    }

    if (on) {
        flags |= O_NONBLOCK;
    } else {
        flags &= ~O_NONBLOCK;
    }

    if (::fcntl(fd, F_SETFL, flags) < 0) {
        throwSystemError("fcntl F_SETFL");
    }
}

Socket::Socket() : fd_(createNonBlockingSocket()) {}

Socket::Socket(int fd) : fd_(fd) {
    if (fd_ < 0) {
        throw std::invalid_argument("Socket fd must be non-negative");
    }
}

Socket::~Socket() {
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

Socket::Socket(Socket&& other) noexcept : fd_(other.fd_) {
    other.fd_ = -1;
}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) {
            ::close(fd_);
        }
        fd_ = other.fd_;
        other.fd_ = -1;
    }
    return *this;
}

int Socket::fd() const {
    return fd_;
}

int Socket::release() {
    int oldFd = fd_;
    fd_ = -1;
    return oldFd;
}

void Socket::bindAddress(const InetAddress& localAddr) {
    if (::bind(fd_, reinterpret_cast<const sockaddr*>(localAddr.getSockAddr()), localAddr.length()) < 0) {
        throwSystemError("bind");
    }
}

void Socket::listen() {
    if (::listen(fd_, SOMAXCONN) < 0) {
        throwSystemError("listen");
    }
}

int Socket::accept(InetAddress* peerAddr) {
    sockaddr_in addr{};
    socklen_t len = static_cast<socklen_t>(sizeof(addr));
    int connFd = ::accept4(fd_, reinterpret_cast<sockaddr*>(&addr), &len, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (connFd >= 0 && peerAddr != nullptr) {
        *peerAddr = InetAddress(addr);
    }
    return connFd;
}

void Socket::setReuseAddr(bool on) {
    int optval = on ? 1 : 0;
    if (::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0) {
        throwSystemError("setsockopt SO_REUSEADDR");
    }
}

void Socket::setReusePort(bool on) {
    int optval = on ? 1 : 0;
    if (::setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval)) < 0) {
        throwSystemError("setsockopt SO_REUSEPORT");
    }
}

void Socket::setNonBlocking(bool on) {
    live_server::net::setNonBlocking(fd_, on);
}

void Socket::shutdownWrite() {
    if (::shutdown(fd_, SHUT_WR) < 0 && errno != ENOTCONN) {
        throwSystemError("shutdownWrite");
    }
}

} // namespace live_server::net
