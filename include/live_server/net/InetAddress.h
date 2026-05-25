#pragma once

#include <netinet/in.h>

#include <cstdint>
#include <string>

namespace live_server::net {

// InetAddress is a small value type around sockaddr_in.
// It keeps socket API details out of higher-level TCP classes.
class InetAddress {
public:
    InetAddress();
    explicit InetAddress(uint16_t port, const std::string& ip = "0.0.0.0");
    explicit InetAddress(const sockaddr_in& addr);

    const sockaddr_in* getSockAddr() const;
    sockaddr_in* getSockAddr();
    socklen_t length() const;

    std::string toIp() const;
    uint16_t toPort() const;
    std::string toIpPort() const;

private:
    sockaddr_in addr_{};
};

} // namespace live_server::net
