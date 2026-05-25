#pragma once

#include <string>

namespace live_server::db {

struct MySQLConfig {
    std::string host{"127.0.0.1"};
    int port{3306};
    std::string user{"root"};
    std::string password{"123456"};
    std::string database{"live_room"};
};

} // namespace live_server::db
