#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace live_server::protocol {

// V1 直播间协议解析结果。hasXxx 用于区分“字段缺失”和“字段值为 0”。
struct JsonMessage {
    std::string type;
    int64_t uid{0};
    int64_t roomId{0};
    std::string content;

    bool hasUid{false};
    bool hasRoomId{false};
    bool hasContent{false};
};

struct ParseResult {
    bool ok{false};
    JsonMessage message;
    std::string error;
};

// 手写简化版 JSON 编解码器，只支持当前固定协议需要的扁平对象、
// 字符串字段和整数字段，不作为通用 JSON 库使用。
class JsonCodec {
public:
    static ParseResult parse(const std::string& line);

    static std::string makeAck(const std::string& type, int code);
    static std::string makeRoomAck(const std::string& type, int code, int64_t roomId);
    static std::string makeDanmu(int64_t uid, int64_t roomId, const std::string& content);
    static std::string makeError(int code, const std::string& message);

private:
    static std::string escapeString(const std::string& value);
};

} // namespace live_server::protocol
