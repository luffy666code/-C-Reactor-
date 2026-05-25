#include "live_server/cache/RedisClient.h"

#include "live_server/log/Logger.h"

#include <cstdarg>
#include <string>
#include <utility>

namespace live_server::cache {

RedisClient::~RedisClient() {
    std::lock_guard<std::mutex> lock(mutex_);
    closeLocked();
}

bool RedisClient::connect(const RedisConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = config;
    closeLocked();
    return connectLocked();
}

bool RedisClient::reconnect() {
    std::lock_guard<std::mutex> lock(mutex_);
    closeLocked();
    return connectLocked();
}

bool RedisClient::ping() {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("PING");
    if (!reply || reply->type != REDIS_REPLY_STATUS || std::string(reply->str) != "PONG") {
        LOG_ERROR("redis ping failed");
        return false;
    }
    return true;
}

bool RedisClient::incr(const std::string& key, long long* value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("INCR %s", key.c_str());
    if (!parseIntegerReply(reply.get(), value)) {
        LOG_ERROR("redis INCR failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::decr(const std::string& key, long long* value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("DECR %s", key.c_str());
    if (!parseIntegerReply(reply.get(), value)) {
        LOG_ERROR("redis DECR failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::setInt(const std::string& key, long long value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("SET %s %lld", key.c_str(), value);
    if (!reply || !isStatusOk(reply.get())) {
        LOG_ERROR("redis SET failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::sadd(const std::string& key, const std::string& member) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("SADD %s %s", key.c_str(), member.c_str());
    if (!reply || reply->type == REDIS_REPLY_ERROR) {
        LOG_ERROR("redis SADD failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::srem(const std::string& key, const std::string& member) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("SREM %s %s", key.c_str(), member.c_str());
    if (!reply || reply->type == REDIS_REPLY_ERROR) {
        LOG_ERROR("redis SREM failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::lpush(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("LPUSH %s %b", key.c_str(), value.data(), value.size());
    if (!reply || reply->type == REDIS_REPLY_ERROR) {
        LOG_ERROR("redis LPUSH failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::ltrim(const std::string& key, long long start, long long stop) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("LTRIM %s %lld %lld", key.c_str(), start, stop);
    if (!reply || !isStatusOk(reply.get())) {
        LOG_ERROR("redis LTRIM failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::zincrby(const std::string& key, double score, const std::string& member) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("ZINCRBY %s %f %s", key.c_str(), score, member.c_str());
    if (!reply || reply->type == REDIS_REPLY_ERROR) {
        LOG_ERROR("redis ZINCRBY failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::expire(const std::string& key, int seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto reply = commandLocked("EXPIRE %s %d", key.c_str(), seconds);
    if (!reply || reply->type == REDIS_REPLY_ERROR) {
        LOG_ERROR("redis EXPIRE failed key=" + key);
        return false;
    }
    return true;
}

bool RedisClient::connectLocked() {
    context_ = redisConnect(config_.host.c_str(), config_.port);
    if (context_ == nullptr || context_->err != 0) {
        std::string error = context_ != nullptr ? context_->errstr : "null context";
        LOG_ERROR("redis connect failed host=" + config_.host + " port=" + std::to_string(config_.port) +
                  " error=" + error);
        closeLocked();
        return false;
    }

    connected_ = true;

    if (!config_.password.empty()) {
        auto authReply = commandLocked("AUTH %s", config_.password.c_str());
        if (!authReply || !isStatusOk(authReply.get())) {
            LOG_ERROR("redis auth failed");
            closeLocked();
            return false;
        }
    }

    if (config_.db != 0) {
        auto selectReply = commandLocked("SELECT %d", config_.db);
        if (!selectReply || !isStatusOk(selectReply.get())) {
            LOG_ERROR("redis select db failed db=" + std::to_string(config_.db));
            closeLocked();
            return false;
        }
    }

    LOG_INFO("redis connected host=" + config_.host + " port=" + std::to_string(config_.port));
    return true;
}

void RedisClient::closeLocked() {
    if (context_ != nullptr) {
        redisFree(context_);
        context_ = nullptr;
    }
    connected_ = false;
}

RedisClient::ReplyPtr RedisClient::commandLocked(const char* format, ...) {
    if (!connected_ || context_ == nullptr) {
        if (!connectLocked()) {
            return nullptr;
        }
    }

    va_list args;
    va_start(args, format);
    auto* rawReply = static_cast<redisReply*>(redisvCommand(context_, format, args));
    va_end(args);

    if (rawReply == nullptr || context_->err != 0) {
        ReplyPtr firstReply(rawReply);
        std::string error = context_ != nullptr ? context_->errstr : "null context";
        LOG_ERROR("redis command failed error=" + error);
        closeLocked();
        if (!connectLocked()) {
            return firstReply;
        }

        va_start(args, format);
        rawReply = static_cast<redisReply*>(redisvCommand(context_, format, args));
        va_end(args);
    }

    return ReplyPtr(rawReply);
}

bool RedisClient::isStatusOk(const redisReply* reply) const {
    return reply != nullptr && reply->type == REDIS_REPLY_STATUS && std::string(reply->str) == "OK";
}

bool RedisClient::parseIntegerReply(const redisReply* reply, long long* value) const {
    if (reply == nullptr || reply->type != REDIS_REPLY_INTEGER) {
        return false;
    }
    if (value != nullptr) {
        *value = reply->integer;
    }
    return true;
}

} // namespace live_server::cache
