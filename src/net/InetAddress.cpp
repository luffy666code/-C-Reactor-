#include "live_server/net/InetAddress.h"

#include <arpa/inet.h>
#include <cstring>
#include <stdexcept>

namespace live_server::net {

InetAddress::InetAddress() {
    std::memset(&addr_, 0, sizeof(addr_));
    addr_.sin_family = AF_INET;
}

InetAddress::InetAddress(uint16_t port, const std::string& ip) {
    std::memset(&addr_, 0, sizeof(addr_));
    addr_.sin_family = AF_INET;
    addr_.sin_port = htons(port);
    if (::inet_pton(AF_INET, ip.c_str(), &addr_.sin_addr) <= 0) {
        throw std::runtime_error("invalid IPv4 address: " + ip);
    }
}

InetAddress::InetAddress(const sockaddr_in& addr) : addr_(addr) {}

const sockaddr_in* InetAddress::getSockAddr() const {
    return &addr_;
}

sockaddr_in* InetAddress::getSockAddr() {
    return &addr_;
}

socklen_t InetAddress::length() const {
    return static_cast<socklen_t>(sizeof(addr_));
}

std::string InetAddress::toIp() const {
    char buf[INET_ADDRSTRLEN] = {0};
    if (::inet_ntop(AF_INET, &addr_.sin_addr, buf, sizeof(buf)) == nullptr) {
        return "";
    }
    return buf;
}

uint16_t InetAddress::toPort() const {
    return ntohs(addr_.sin_port);
}

std::string InetAddress::toIpPort() const {
    return toIp() + ":" + std::to_string(toPort());
}

} // namespace live_server::net
