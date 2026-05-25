#include "live_server/business/Room.h"

namespace live_server::business {

Room::Room(int64_t roomId) : roomId_(roomId) {}

int64_t Room::id() const {
    return roomId_;
}

void Room::join(int fd) {
    members_.insert(fd);
}

void Room::quit(int fd) {
    members_.erase(fd);
}

bool Room::contains(int fd) const {
    return members_.find(fd) != members_.end();
}

bool Room::empty() const {
    return members_.empty();
}

const std::unordered_set<int>& Room::members() const {
    return members_;
}

} // namespace live_server::business
