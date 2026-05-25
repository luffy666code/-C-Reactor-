#include "live_server/log/LogBuffer.h"

namespace live_server::log {

void LogBuffer::append(const std::string& message) {
    buffer_.append(message);
}

void LogBuffer::clear() {
    buffer_.clear();
}

bool LogBuffer::empty() const {
    return buffer_.empty();
}

size_t LogBuffer::size() const {
    return buffer_.size();
}

std::string& LogBuffer::data() {
    return buffer_;
}

const std::string& LogBuffer::data() const {
    return buffer_;
}

} // namespace live_server::log
