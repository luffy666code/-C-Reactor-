#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

class SocketGuard {
public:
    SocketGuard() = default;
    explicit SocketGuard(int fd) : fd_(fd) {}
    ~SocketGuard() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    SocketGuard(const SocketGuard&) = delete;
    SocketGuard& operator=(const SocketGuard&) = delete;

    SocketGuard(SocketGuard&& other) noexcept : fd_(other.fd_) {
        other.fd_ = -1;
    }

    SocketGuard& operator=(SocketGuard&& other) noexcept {
        if (this != &other) {
            if (fd_ >= 0) {
                ::close(fd_);
            }
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }

    int fd() const {
        return fd_;
    }

    explicit operator bool() const {
        return fd_ >= 0;
    }

private:
    int fd_{-1};
};

struct Config {
    std::string serverIp;
    int serverPort{0};
    int connectionCount{0};
    int64_t roomId{0};
    int danmuPerConnection{0};
    int intervalMs{0};
};

struct Metrics {
    std::atomic<int64_t> successConnections{0};
    std::atomic<int64_t> failedConnections{0};
    std::atomic<int64_t> totalSendMessages{0};
    std::atomic<int64_t> totalRecvMessages{0};
    std::atomic<int64_t> errorResponses{0};
    std::atomic<int64_t> latencySamples{0};
    std::atomic<int64_t> totalLatencyUs{0};
};

std::string makeJoin(int64_t uid, int64_t roomId) {
    return "{\"type\":\"join\",\"uid\":" + std::to_string(uid) +
           ",\"room_id\":" + std::to_string(roomId) + "}\n";
}

std::string makeDanmu(int64_t uid, int64_t roomId, int index) {
    return "{\"type\":\"danmu\",\"uid\":" + std::to_string(uid) +
           ",\"room_id\":" + std::to_string(roomId) +
           ",\"content\":\"benchmark message " + std::to_string(index) + "\"}\n";
}

std::string makeHeartbeat(int64_t uid) {
    return "{\"type\":\"heartbeat\",\"uid\":" + std::to_string(uid) + "}\n";
}

std::string makeQuit(int64_t uid, int64_t roomId) {
    return "{\"type\":\"quit\",\"uid\":" + std::to_string(uid) +
           ",\"room_id\":" + std::to_string(roomId) + "}\n";
}

bool sendAll(int fd, const std::string& message) {
    const char* data = message.data();
    size_t left = message.size();
    while (left > 0) {
        ssize_t n = ::send(fd, data, left, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        data += n;
        left -= static_cast<size_t>(n);
    }
    return true;
}

void recordRecvBuffer(const std::string& buffer, Metrics* metrics) {
    size_t lines = 0;
    for (char ch : buffer) {
        if (ch == '\n') {
            ++lines;
        }
    }
    if (lines == 0 && !buffer.empty()) {
        lines = 1;
    }

    metrics->totalRecvMessages.fetch_add(static_cast<int64_t>(lines), std::memory_order_relaxed);

    size_t errorCount = 0;
    size_t pos = 0;
    while ((pos = buffer.find("\"type\":\"error\"", pos)) != std::string::npos) {
        ++errorCount;
        pos += std::strlen("\"type\":\"error\"");
    }
    if (errorCount > 0) {
        metrics->errorResponses.fetch_add(static_cast<int64_t>(errorCount), std::memory_order_relaxed);
    }
}

bool recvOnce(int fd, Metrics* metrics, std::string* out) {
    char buf[4096];
    while (true) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            out->assign(buf, static_cast<size_t>(n));
            recordRecvBuffer(*out, metrics);
            return true;
        }
        if (n == 0) {
            return false;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false;
        }
        return false;
    }
}

SocketGuard connectToServer(const Config& config) {
    SocketGuard sock(::socket(AF_INET, SOCK_STREAM, 0));
    if (!sock) {
        return {};
    }

    timeval timeout{};
    timeout.tv_sec = 3;
    timeout.tv_usec = 0;
    ::setsockopt(sock.fd(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    ::setsockopt(sock.fd(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(config.serverPort));
    if (::inet_pton(AF_INET, config.serverIp.c_str(), &addr.sin_addr) <= 0) {
        return {};
    }

    if (::connect(sock.fd(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        return {};
    }

    return sock;
}

void clientWorker(const Config& config, int index, Metrics* metrics) {
    const int64_t uid = 100000 + index;
    SocketGuard sock = connectToServer(config);
    if (!sock) {
        metrics->failedConnections.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    metrics->successConnections.fetch_add(1, std::memory_order_relaxed);

    std::string recvBuffer;
    if (sendAll(sock.fd(), makeJoin(uid, config.roomId))) {
        metrics->totalSendMessages.fetch_add(1, std::memory_order_relaxed);
        recvOnce(sock.fd(), metrics, &recvBuffer);
    }

    for (int i = 0; i < config.danmuPerConnection; ++i) {
        const std::string danmu = makeDanmu(uid, config.roomId, i);
        const auto begin = std::chrono::steady_clock::now();
        if (!sendAll(sock.fd(), danmu)) {
            break;
        }
        metrics->totalSendMessages.fetch_add(1, std::memory_order_relaxed);

        // 简化统计：danmu 发出后收到任意一条响应或广播，就认为该请求有一次延迟样本。
        if (recvOnce(sock.fd(), metrics, &recvBuffer)) {
            const auto end = std::chrono::steady_clock::now();
            const auto latencyUs = std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count();
            metrics->totalLatencyUs.fetch_add(latencyUs, std::memory_order_relaxed);
            metrics->latencySamples.fetch_add(1, std::memory_order_relaxed);
        }

        if ((i + 1) % 5 == 0) {
            if (sendAll(sock.fd(), makeHeartbeat(uid))) {
                metrics->totalSendMessages.fetch_add(1, std::memory_order_relaxed);
                recvOnce(sock.fd(), metrics, &recvBuffer);
            }
        }

        if (config.intervalMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(config.intervalMs));
        }
    }

    if (sendAll(sock.fd(), makeQuit(uid, config.roomId))) {
        metrics->totalSendMessages.fetch_add(1, std::memory_order_relaxed);
        recvOnce(sock.fd(), metrics, &recvBuffer);
    }
}

bool parseArgs(int argc, char* argv[], Config* config) {
    if (argc != 7) {
        return false;
    }

    config->serverIp = argv[1];
    config->serverPort = std::stoi(argv[2]);
    config->connectionCount = std::stoi(argv[3]);
    config->roomId = std::stoll(argv[4]);
    config->danmuPerConnection = std::stoi(argv[5]);
    config->intervalMs = std::stoi(argv[6]);

    return config->serverPort > 0 &&
           config->serverPort <= 65535 &&
           config->connectionCount > 0 &&
           config->roomId > 0 &&
           config->danmuPerConnection >= 0 &&
           config->intervalMs >= 0;
}

void printUsage(const char* program) {
    std::cerr << "Usage: " << program
              << " <server_ip> <server_port> <connection_count> <room_id> <danmu_per_connection> <interval_ms>\n"
              << "Example: " << program << " 127.0.0.1 8080 100 888 10 100\n";
}

} // namespace

int main(int argc, char* argv[]) {
    ::signal(SIGPIPE, SIG_IGN);

    Config config;
    try {
        if (!parseArgs(argc, argv, &config)) {
            printUsage(argv[0]);
            return EXIT_FAILURE;
        }
    } catch (const std::exception& ex) {
        std::cerr << "invalid arguments: " << ex.what() << '\n';
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    Metrics metrics;
    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(config.connectionCount));

    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < config.connectionCount; ++i) {
        threads.emplace_back(clientWorker, std::cref(config), i, &metrics);
    }

    for (auto& thread : threads) {
        thread.join();
    }
    const auto end = std::chrono::steady_clock::now();

    const auto totalDurationMs = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    const double durationSeconds = totalDurationMs > 0 ? static_cast<double>(totalDurationMs) / 1000.0 : 0.001;
    const int64_t totalSend = metrics.totalSendMessages.load();
    const int64_t latencySamples = metrics.latencySamples.load();
    const double qps = static_cast<double>(totalSend) / durationSeconds;
    const double avgLatencyMs = latencySamples > 0
                                    ? static_cast<double>(metrics.totalLatencyUs.load()) / 1000.0 / latencySamples
                                    : 0.0;

    std::cout << "========== benchmark report ==========\n";
    std::cout << "server: " << config.serverIp << ":" << config.serverPort << '\n';
    std::cout << "room_id: " << config.roomId << '\n';
    std::cout << "total_connections: " << config.connectionCount << '\n';
    std::cout << "success_connections: " << metrics.successConnections.load() << '\n';
    std::cout << "failed_connections: " << metrics.failedConnections.load() << '\n';
    std::cout << "total_send_messages: " << totalSend << '\n';
    std::cout << "total_recv_messages: " << metrics.totalRecvMessages.load() << '\n';
    std::cout << "error_responses: " << metrics.errorResponses.load() << '\n';
    std::cout << "total_duration_ms: " << totalDurationMs << '\n';
    std::cout << "qps: " << qps << '\n';
    std::cout << "avg_latency_ms: " << avgLatencyMs << '\n';
    std::cout << "latency_samples: " << latencySamples << '\n';
    std::cout << "======================================\n";

    return EXIT_SUCCESS;
}
