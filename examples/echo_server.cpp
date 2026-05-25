#include "live_server/net/EventLoop.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/TcpServer.h"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <signal.h>
#include <string>

using live_server::net::EventLoop;
using live_server::net::InetAddress;
using live_server::net::TcpConnectionPtr;
using live_server::net::TcpServer;

int main(int argc, char* argv[]) {
    // A closed peer may cause write(2) to raise SIGPIPE. Ignore it and let
    // TcpConnection handle the write error through errno instead.
    ::signal(SIGPIPE, SIG_IGN);

    std::string ip = "0.0.0.0";
    uint16_t port = 8080;

    if (argc >= 2) {
        ip = argv[1];
    }
    if (argc >= 3) {
        port = static_cast<uint16_t>(std::stoi(argv[2]));
    }

    try {
        EventLoop loop;
        InetAddress listenAddr(port, ip);
        TcpServer server(&loop, listenAddr, "echo_server");

        server.setConnectionCallback([](const TcpConnectionPtr& conn) {
            std::cout << "connection established: fd=" << conn->fd()
                      << " peer=" << conn->peerAddress().toIpPort() << '\n';
        });

        server.setMessageCallback([](const TcpConnectionPtr& conn, const std::string& message) {
            std::cout << "recv " << message.size() << " bytes from "
                      << conn->peerAddress().toIpPort() << '\n';
            conn->send(message);
        });

        server.start();
        loop.loop();
    } catch (const std::exception& ex) {
        std::cerr << "fatal error: " << ex.what() << '\n';
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
