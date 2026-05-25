#include "live_server/repository/DanmuRepository.h"

#include "live_server/log/Logger.h"

#include <string>

namespace live_server::repository {

DanmuRepository::DanmuRepository(live_server::db::MySQLConnectionPool* pool) : pool_(pool) {}

bool DanmuRepository::insertDanmu(int64_t roomId, int64_t uid, const std::string& content) {
    if (pool_ == nullptr) {
        return false;
    }

    auto connection = pool_->acquire();
    if (!connection) {
        LOG_ERROR("insert danmu failed: no mysql connection available");
        return false;
    }

    // 使用 mysql_real_escape_string 处理弹幕内容，避免引号等字符破坏 SQL。
    std::string escapedContent = connection->escapeString(content);
    if (!content.empty() && escapedContent.empty()) {
        LOG_ERROR("insert danmu failed: escape content failed room_id=" + std::to_string(roomId) +
                  " uid=" + std::to_string(uid));
        return false;
    }

    std::string sql = "INSERT INTO `danmu_message`(room_id, uid, content, create_time) VALUES(" +
                      std::to_string(roomId) + "," + std::to_string(uid) + ",'" +
                      escapedContent + "', NOW())";

    if (!connection->execute(sql)) {
        LOG_ERROR("insert danmu failed room_id=" + std::to_string(roomId) + " uid=" + std::to_string(uid));
        return false;
    }

    return true;
}

} // namespace live_server::repository
