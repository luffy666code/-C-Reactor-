#include "live_server/db/MySQLConnectionPool.h"

#include "live_server/log/Logger.h"

#include <string>
#include <utility>

namespace live_server::db {

MySQLConnectionPool::ConnectionHandle::ConnectionHandle(MySQLConnectionPool* pool, MySQLConnection* connection)
    : pool_(pool), connection_(connection) {}

MySQLConnectionPool::ConnectionHandle::~ConnectionHandle() {
    reset();
}

MySQLConnectionPool::ConnectionHandle::ConnectionHandle(ConnectionHandle&& other) noexcept
    : pool_(other.pool_), connection_(other.connection_) {
    other.pool_ = nullptr;
    other.connection_ = nullptr;
}

MySQLConnectionPool::ConnectionHandle& MySQLConnectionPool::ConnectionHandle::operator=(ConnectionHandle&& other) noexcept {
    if (this != &other) {
        reset();
        pool_ = other.pool_;
        connection_ = other.connection_;
        other.pool_ = nullptr;
        other.connection_ = nullptr;
    }
    return *this;
}

MySQLConnection* MySQLConnectionPool::ConnectionHandle::operator->() {
    return connection_;
}

MySQLConnection& MySQLConnectionPool::ConnectionHandle::operator*() {
    return *connection_;
}

MySQLConnectionPool::ConnectionHandle::operator bool() const {
    return connection_ != nullptr;
}

void MySQLConnectionPool::ConnectionHandle::reset() {
    if (pool_ != nullptr && connection_ != nullptr) {
        pool_->release(connection_);
    }
    pool_ = nullptr;
    connection_ = nullptr;
}

MySQLConnectionPool::~MySQLConnectionPool() {
    stop();
}

bool MySQLConnectionPool::start(const MySQLConfig& config, size_t poolSize) {
    std::lock_guard<std::mutex> lock(mutex_);
    stopped_ = false;

    for (size_t i = 0; i < poolSize; ++i) {
        auto connection = std::make_unique<MySQLConnection>();
        if (!connection->connect(config)) {
            LOG_ERROR("mysql pool create connection failed index=" + std::to_string(i));
            continue;
        }
        available_.push(connection.get());
        connections_.push_back(std::move(connection));
    }

    LOG_INFO("mysql connection pool started, size=" + std::to_string(connections_.size()));
    return !connections_.empty();
}

void MySQLConnectionPool::stop() {
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (stopped_) {
            return;
        }
        stopped_ = true;
        while (!available_.empty()) {
            available_.pop();
        }

        // 等待已经借出的连接通过 ConnectionHandle 归还，避免 stop/析构时释放仍在使用的 MYSQL*。
        condition_.notify_all();
        condition_.wait(lock, [this] {
            return activeCount_ == 0;
        });
        connections_.clear();
    }
    condition_.notify_all();
    LOG_INFO("mysql connection pool stopped");
}

MySQLConnectionPool::ConnectionHandle MySQLConnectionPool::acquire() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (connections_.empty()) {
        return {};
    }

    condition_.wait(lock, [this] {
        return stopped_ || !available_.empty();
    });

    if (stopped_ || available_.empty()) {
        return {};
    }

    MySQLConnection* connection = available_.front();
    available_.pop();
    ++activeCount_;
    return ConnectionHandle(this, connection);
}

void MySQLConnectionPool::release(MySQLConnection* connection) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeCount_ > 0) {
            --activeCount_;
        }
        if (stopped_ || connection == nullptr) {
            condition_.notify_all();
            return;
        }
        available_.push(connection);
    }
    condition_.notify_all();
}

} // namespace live_server::db
