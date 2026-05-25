#pragma once

#include "live_server/db/MySQLConfig.h"

#include <mysql/mysql.h>

#include <string>

namespace live_server::db {

class MySQLConnection {
public:
    MySQLConnection() = default;
    ~MySQLConnection();

    MySQLConnection(const MySQLConnection&) = delete;
    MySQLConnection& operator=(const MySQLConnection&) = delete;

    bool connect(const MySQLConfig& config);
    bool reconnect();
    bool execute(const std::string& sql);
    std::string escapeString(const std::string& value);
    bool alive();
    const std::string& lastError() const;

private:
    void close();

    MySQLConfig config_;
    MYSQL* mysql_{nullptr};
    std::string lastError_;
};

} // namespace live_server::db
