#pragma once

#include <string>

namespace live_server::cache {

struct RedisConfig {
    std::string host{"127.0.0.1"};
    int port{6379};
    std::string password;
    int db{0};
};

} // namespace live_server::cache
