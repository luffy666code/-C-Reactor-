#include "live_server/base/ThreadPool.h"
#include "live_server/base/TimerManager.h"
#include "live_server/business/DanmuService.h"
#include "live_server/cache/RedisClient.h"
#include "live_server/cache/RedisConfig.h"
#include "live_server/db/MySQLConfig.h"
#include "live_server/db/MySQLConnectionPool.h"
#include "live_server/limit/IpConnectionLimiter.h"
#include "live_server/limit/RateLimiter.h"
#include "live_server/log/Logger.h"
#include "live_server/net/EventLoop.h"
#include "live_server/net/InetAddress.h"
#include "live_server/net/TcpServer.h"
#include "live_server/repository/DanmuRepository.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <mutex>
#include <signal.h>
#include <string>
#include <thread>
#include <unordered_map>

using live_server::business::DanmuService;
using live_server::base::ThreadPool;
using live_server::base::TimerClock;
using live_server::base::TimerManager;
using live_server::cache::RedisClient;
using live_server::cache::RedisConfig;
using live_server::db::MySQLConfig;
using live_server::db::MySQLConnectionPool;
using live_server::limit::IpConnectionLimiter;
using live_server::limit::RateLimiter;
using live_server::net::EventLoop;
using live_server::net::InetAddress;
using live_server::net::TcpConnectionPtr;
using live_server::net::TcpConnectionWeakPtr;
using live_server::net::TcpServer;
using live_server::repository::DanmuRepository;

namespace {

constexpr std::chrono::milliseconds kHeartbeatTimeoutMs{60000};
constexpr std::chrono::milliseconds kTimerCheckIntervalMs{1000};
constexpr size_t kMySQLPoolSize = 4;
constexpr int kMaxConnectionsPerIp = 20;

class AcceptedConnectionRegistry {
public:
    void add(int fd, const std::string& ip) {
        std::lock_guard<std::mutex> lock(mutex_);
        fdToIp_[fd] = ip;
    }

    bool remove(int fd, std::string* ip) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = fdToIp_.find(fd);
        if (it == fdToIp_.end()) {
            return false;
        }

        if (ip != nullptr) {
            *ip = it->second;
        }
        fdToIp_.erase(it);
        return true;
    }

    bool contains(int fd) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return fdToIp_.find(fd) != fdToIp_.end();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<int, std::string> fdToIp_;
};

// TCP 是字节流：一次 read 可能读到半条 JSON，也可能读到多条 JSON。
// 因此这里按 fd 维护输入缓冲区，只把 '\n' 分隔出的完整行交给业务层。
class LineDispatcher {
public:
    LineDispatcher(DanmuService* service, ThreadPool* threadPool)
        : service_(service), threadPool_(threadPool) {}

    void onMessage(const TcpConnectionPtr& conn, const std::string& data) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string& buffer = buffers_[conn->fd()];
        buffer.append(data);

        size_t pos = 0;
        while ((pos = buffer.find('\n')) != std::string::npos) {
            std::string line = buffer.substr(0, pos);
            buffer.erase(0, pos + 1);

            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.empty()) {
                TcpConnectionWeakPtr weakConn = conn;
                DanmuService* service = service_;
                std::string taskLine = std::move(line);
                bool submitted = threadPool_->submit([service, weakConn, taskLine = std::move(taskLine)] {
                    // 任务排队期间连接可能已经关闭；weak_ptr lock 失败说明连接对象已释放。
                    auto lockedConn = weakConn.lock();
                    if (!lockedConn || !lockedConn->connected()) {
                        return;
                    }

                    service->onMessage(lockedConn, taskLine);
                });
                if (!submitted) {
                    LOG_ERROR("submit business task failed fd=" + std::to_string(conn->fd()));
                    conn->send("{\"type\":\"error\",\"code\":400,\"message\":\"business thread pool stopped\"}\n");
                }
            }
        }

        // 防止恶意客户端一直不发换行导致连接级缓冲无限增长。
        constexpr size_t kMaxLineBufferSize = 64 * 1024;
        if (buffer.size() > kMaxLineBufferSize) {
            LOG_WARN("line buffer too long fd=" + std::to_string(conn->fd()));
            conn->send("{\"type\":\"error\",\"code\":400,\"message\":\"line too long\"}\n");
            buffer.clear();
        }
    }

    void onConnectionClosed(const TcpConnectionPtr& conn) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            buffers_.erase(conn->fd());
        }
        service_->onConnectionClosed(conn);
    }

private:
    DanmuService* service_;
    ThreadPool* threadPool_;
    std::mutex mutex_;
    std::unordered_map<int, std::string> buffers_;
};

class LoggerGuard {
public:
    explicit LoggerGuard(const std::string& filePath) {
        started_ = live_server::log::Logger::instance().start(filePath);
        if (started_) {
            LOG_INFO("async logger started file=" + filePath);
        } else {
            std::cerr << "failed to start async logger: " << filePath << '\n';
        }
    }

    ~LoggerGuard() {
        if (started_) {
            LOG_INFO("async logger stopping");
            live_server::log::Logger::instance().stop();
        }
    }

private:
    bool started_{false};
};

class TimerWorker {
public:
    explicit TimerWorker(TimerManager* timerManager) : timerManager_(timerManager) {}

    ~TimerWorker() {
        stop();
    }

    void start() {
        running_ = true;
        LOG_INFO("timer manager started");
        thread_ = std::thread([this] {
            while (running_.load()) {
                std::this_thread::sleep_for(kTimerCheckIntervalMs);
                auto expiredConnections = timerManager_->handleExpired(TimerClock::now());

                // 先拿快照再关闭连接；TimerManager 内部不会在持锁状态下做 IO。
                for (const auto& conn : expiredConnections) {
                    if (!conn || !conn->connected()) {
                        continue;
                    }
                    LOG_WARN("heartbeat timeout close fd=" + std::to_string(conn->fd()));
                    conn->send("{\"type\":\"error\",\"code\":408,\"message\":\"heartbeat timeout\"}\n");
                    conn->forceClose();
                }
            }
        });
    }

    void stop() {
        running_ = false;
        if (thread_.joinable()) {
            thread_.join();
        }
        LOG_INFO("timer manager stopped");
    }

private:
    TimerManager* timerManager_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

} // namespace

int main(int argc, char* argv[]) {
    // 对端关闭后继续 write 可能触发 SIGPIPE；忽略信号，交给 errno 路径处理。
    ::signal(SIGPIPE, SIG_IGN);

    std::string ip = "0.0.0.0";
    uint16_t port = 8080;
    size_t businessThreadCount = 4;
    RedisConfig redisConfig;
    MySQLConfig mysqlConfig;

    if (argc >= 2) {
        ip = argv[1];
    }
    if (argc >= 3) {
        port = static_cast<uint16_t>(std::stoi(argv[2]));
    }
    if (argc >= 4) {
        businessThreadCount = std::max<size_t>(1, static_cast<size_t>(std::stoul(argv[3])));
    }
    if (argc >= 5) {
        redisConfig.host = argv[4];
    }
    if (argc >= 6) {
        redisConfig.port = std::stoi(argv[5]);
    }

    try {
        LoggerGuard loggerGuard("logs/live_room_server.log");
        RedisClient redisClient;
        if (!redisClient.connect(redisConfig)) {
            LOG_WARN("redis unavailable, server will continue with in-memory room state");
        }
        MySQLConnectionPool mysqlPool;
        if (!mysqlPool.start(mysqlConfig, kMySQLPoolSize)) {
            LOG_WARN("mysql unavailable, danmu persistence will be degraded");
        }
        DanmuRepository danmuRepository(&mysqlPool);

        EventLoop loop;
        InetAddress listenAddr(port, ip);
        TcpServer server(&loop, listenAddr, "live_room_server");
        TimerManager timerManager;
        ThreadPool businessPool(businessThreadCount);
        RateLimiter rateLimiter;
        IpConnectionLimiter ipConnectionLimiter(kMaxConnectionsPerIp);
        AcceptedConnectionRegistry acceptedConnections;
        DanmuService danmuService(&timerManager,
                                  &redisClient,
                                  &danmuRepository,
                                  &rateLimiter,
                                  &businessPool,
                                  kHeartbeatTimeoutMs);
        LineDispatcher dispatcher(&danmuService, &businessPool);
        TimerWorker timerWorker(&timerManager);

        businessPool.start();
        std::cout << "business thread pool started, threads=" << businessThreadCount << '\n';
        LOG_INFO("live_room_server starting ip=" + ip + " port=" + std::to_string(port) +
                 " business_threads=" + std::to_string(businessThreadCount) +
                 " redis=" + redisConfig.host + ":" + std::to_string(redisConfig.port));

        server.setConnectionCallback([&timerManager, &ipConnectionLimiter, &acceptedConnections](const TcpConnectionPtr& conn) {
            const std::string peerIp = conn->peerAddress().toIp();
            if (!ipConnectionLimiter.onConnect(peerIp)) {
                // onConnect 返回 false 时没有增加计数；不写入 acceptedConnections，关闭回调也不会扣减。
                LOG_WARN("ip connection limited ip=" + peerIp + " fd=" + std::to_string(conn->fd()));
                conn->send("{\"type\":\"error\",\"code\":429,\"message\":\"too many connections from this ip\"}\n");
                conn->forceClose();
                return;
            }

            acceptedConnections.add(conn->fd(), peerIp);
            std::cout << "client connected fd=" << conn->fd()
                      << " peer=" << conn->peerAddress().toIpPort() << '\n';
            LOG_INFO("client connected fd=" + std::to_string(conn->fd()) +
                     " peer=" + conn->peerAddress().toIpPort());
            // 新连接先注册一个默认超时时间；后续 join/danmu/heartbeat 会刷新。
            timerManager.addOrUpdate(conn->fd(), conn, TimerClock::now() + kHeartbeatTimeoutMs);
        });

        server.setMessageCallback([&dispatcher, &acceptedConnections](const TcpConnectionPtr& conn, const std::string& data) {
            if (!acceptedConnections.contains(conn->fd())) {
                return;
            }
            dispatcher.onMessage(conn, data);
        });

        server.setCloseCallback([&dispatcher, &ipConnectionLimiter, &acceptedConnections](const TcpConnectionPtr& conn) {
            std::string peerIp;
            if (acceptedConnections.remove(conn->fd(), &peerIp)) {
                ipConnectionLimiter.onDisconnect(peerIp);
            }
            dispatcher.onConnectionClosed(conn);
        });

        server.start();
        LOG_INFO("server start complete");
        timerWorker.start();
        loop.loop();
    } catch (const std::exception& ex) {
        std::cerr << "fatal error: " << ex.what() << '\n';
        LOG_ERROR(std::string("fatal error: ") + ex.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
