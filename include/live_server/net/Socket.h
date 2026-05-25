#pragma once

#include "live_server/net/InetAddress.h"

namespace live_server::net {

// RAII wrapper for a Linux TCP socket descriptor.
// The class owns the fd and closes it in the destructor.
class Socket {
public:
    Socket();
    explicit Socket(int fd);
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    int fd() const;
    int release();

    void bindAddress(const InetAddress& localAddr);
    void listen();
    int accept(InetAddress* peerAddr);

    void setReuseAddr(bool on);
    void setReusePort(bool on);
    void setNonBlocking(bool on);
    void shutdownWrite();

private:
    int fd_{-1};
};

int createNonBlockingSocket();
void setNonBlocking(int fd, bool on);

} // namespace live_server::net
