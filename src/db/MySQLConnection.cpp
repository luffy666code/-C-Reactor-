#include "live_server/db/MySQLConnection.h"

#include "live_server/log/Logger.h"

#include <vector>

namespace live_server::db {

MySQLConnection::~MySQLConnection() {
    close();
}

bool MySQLConnection::connect(const MySQLConfig& config) {
    config_ = config;
    close();

    mysql_ = mysql_init(nullptr);
    if (mysql_ == nullptr) {
        lastError_ = "mysql_init failed";
        LOG_ERROR(lastError_);
        return false;
    }

    if (mysql_real_connect(mysql_,
                           config_.host.c_str(),
                           config_.user.c_str(),
                           config_.password.c_str(),
                           config_.database.c_str(),
                           static_cast<unsigned int>(config_.port),
                           nullptr,
                           0) == nullptr) {
        lastError_ = mysql_error(mysql_);
        LOG_ERROR("mysql connect failed: " + lastError_);
        close();
        return false;
    }

    mysql_set_character_set(mysql_, "utf8mb4");
    return true;
}

bool MySQLConnection::reconnect() {
    return connect(config_);
}

bool MySQLConnection::execute(const std::string& sql) {
    if (!alive() && !reconnect()) {
        return false;
    }

    if (mysql_query(mysql_, sql.c_str()) != 0) {
        lastError_ = mysql_error(mysql_);
        LOG_ERROR("mysql execute failed: " + lastError_);
        return false;
    }
    return true;
}

std::string MySQLConnection::escapeString(const std::string& value) {
    if (!alive() && !reconnect()) {
        return "";
    }

    std::vector<char> buffer(value.size() * 2 + 1);
    unsigned long len = mysql_real_escape_string(mysql_, buffer.data(), value.data(), value.size());
    return std::string(buffer.data(), len);
}

bool MySQLConnection::alive() {
    if (mysql_ == nullptr) {
        return false;
    }
    if (mysql_ping(mysql_) != 0) {
        lastError_ = mysql_error(mysql_);
        LOG_WARN("mysql ping failed: " + lastError_);
        return false;
    }
    return true;
}

const std::string& MySQLConnection::lastError() const {
    return lastError_;
}

void MySQLConnection::close() {
    if (mysql_ != nullptr) {
        mysql_close(mysql_);
        mysql_ = nullptr;
    }
}

} // namespace live_server::db
