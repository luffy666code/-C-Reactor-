#pragma once

#include "live_server/cache/RedisConfig.h"

#include <hiredis/hiredis.h>

#include <memory>
#include <mutex>
#include <string>

namespace live_server::cache {

class RedisClient {
public:
    RedisClient() = default;
    ~RedisClient();

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;

    bool connect(const RedisConfig& config);
    bool reconnect();
    bool ping();

    bool incr(const std::string& key, long long* value = nullptr);
    bool decr(const std::string& key, long long* value = nullptr);
    bool setInt(const std::string& key, long long value);
    bool sadd(const std::string& key, const std::string& member);
    bool srem(const std::string& key, const std::string& member);
    bool lpush(const std::string& key, const std::string& value);
    bool ltrim(const std::string& key, long long start, long long stop);
    bool zincrby(const std::string& key, double score, const std::string& member);
    bool expire(const std::string& key, int seconds);

private:
    struct ReplyDeleter {
        void operator()(redisReply* reply) const {
            if (reply != nullptr) {
                freeReplyObject(reply);
            }
        }
    };

    using ReplyPtr = std::unique_ptr<redisReply, ReplyDeleter>;

    bool connectLocked();
    void closeLocked();
    ReplyPtr commandLocked(const char* format, ...);
    bool isStatusOk(const redisReply* reply) const;
    bool parseIntegerReply(const redisReply* reply, long long* value) const;

    std::mutex mutex_;
    RedisConfig config_;
    redisContext* context_{nullptr};
    bool connected_{false};
};

} // namespace live_server::cache
