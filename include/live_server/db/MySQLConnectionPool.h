#pragma once

#include "live_server/db/MySQLConfig.h"
#include "live_server/db/MySQLConnection.h"

#include <cstddef>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <queue>
#include <vector>

namespace live_server::db {

class MySQLConnectionPool {
public:
    class ConnectionHandle {
    public:
        ConnectionHandle() = default;
        ConnectionHandle(MySQLConnectionPool* pool, MySQLConnection* connection);
        ~ConnectionHandle();

        ConnectionHandle(const ConnectionHandle&) = delete;
        ConnectionHandle& operator=(const ConnectionHandle&) = delete;

        ConnectionHandle(ConnectionHandle&& other) noexcept;
        ConnectionHandle& operator=(ConnectionHandle&& other) noexcept;

        MySQLConnection* operator->();
        MySQLConnection& operator*();
        explicit operator bool() const;

    private:
        void reset();

        MySQLConnectionPool* pool_{nullptr};
        MySQLConnection* connection_{nullptr};
    };

    MySQLConnectionPool() = default;
    ~MySQLConnectionPool();

    MySQLConnectionPool(const MySQLConnectionPool&) = delete;
    MySQLConnectionPool& operator=(const MySQLConnectionPool&) = delete;

    bool start(const MySQLConfig& config, size_t poolSize);
    void stop();
    ConnectionHandle acquire();

private:
    void release(MySQLConnection* connection);

    std::mutex mutex_;
    std::condition_variable condition_;
    bool stopped_{true};
    size_t activeCount_{0};
    std::vector<std::unique_ptr<MySQLConnection>> connections_;
    std::queue<MySQLConnection*> available_;
};

} // namespace live_server::db
