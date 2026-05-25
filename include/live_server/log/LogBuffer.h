#pragma once

#include <string>

namespace live_server::log {

// 简单日志缓冲区：前台线程只 append 到内存字符串，后台线程批量写文件。
class LogBuffer {
public:
    void append(const std::string& message);
    void clear();
    bool empty() const;
    size_t size() const;
    std::string& data();
    const std::string& data() const;

private:
    std::string buffer_;
};

} // namespace live_server::log
