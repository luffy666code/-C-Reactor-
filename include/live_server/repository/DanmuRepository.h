#pragma once

#include "live_server/db/MySQLConnectionPool.h"

#include <cstdint>
#include <string>

namespace live_server::repository {

class DanmuRepository {
public:
    explicit DanmuRepository(live_server::db::MySQLConnectionPool* pool);

    bool insertDanmu(int64_t roomId, int64_t uid, const std::string& content);

private:
    live_server::db::MySQLConnectionPool* pool_;
};

} // namespace live_server::repository
