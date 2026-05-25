#pragma once

#include <cstdint>
#include <unordered_set>

namespace live_server::business {

// Room 只保存 fd 集合，不保存 TcpConnection*。
// fd 是房间成员索引；连接对象由 TcpServer 管理，RoomManager 通过 weak_ptr 查找。
class Room {
public:
    explicit Room(int64_t roomId);

    int64_t id() const;
    void join(int fd);
    void quit(int fd);
    bool contains(int fd) const;
    bool empty() const;
    const std::unordered_set<int>& members() const;

private:
    int64_t roomId_;
    std::unordered_set<int> members_;
};

} // namespace live_server::business
