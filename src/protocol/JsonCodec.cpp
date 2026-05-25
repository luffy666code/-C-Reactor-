#include "live_server/protocol/JsonCodec.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <sstream>

namespace live_server::protocol {

namespace {

class Parser {
public:
    explicit Parser(const std::string& input) : input_(input) {}

    bool parseObject(std::unordered_map<std::string, std::string>* fields, std::string* error) {
        skipSpaces();
        if (!consume('{')) {
            *error = "json must start with object";
            return false;
        }

        skipSpaces();
        if (consume('}')) {
            skipSpaces();
            if (pos_ != input_.size()) {
                *error = "unexpected characters after object";
                return false;
            }
            return true;
        }

        while (pos_ < input_.size()) {
            std::string key;
            if (!parseString(&key, error)) {
                return false;
            }

            skipSpaces();
            if (!consume(':')) {
                *error = "missing ':' after key";
                return false;
            }

            skipSpaces();
            std::string value;
            // V1 协议只需要字符串和整数；遇到数组、对象、bool/null 直接报错。
            if (peek() == '"') {
                if (!parseString(&value, error)) {
                    return false;
                }
            } else {
                if (!parseIntegerToken(&value, error)) {
                    return false;
                }
            }
            (*fields)[key] = value;

            skipSpaces();
            if (consume('}')) {
                skipSpaces();
                if (pos_ != input_.size()) {
                    *error = "unexpected characters after object";
                    return false;
                }
                return true;
            }

            if (!consume(',')) {
                *error = "missing ',' between fields";
                return false;
            }
            skipSpaces();
        }

        *error = "unterminated json object";
        return false;
    }

private:
    char peek() const {
        return pos_ < input_.size() ? input_[pos_] : '\0';
    }

    bool consume(char expected) {
        if (peek() != expected) {
            return false;
        }
        ++pos_;
        return true;
    }

    void skipSpaces() {
        while (pos_ < input_.size() && std::isspace(static_cast<unsigned char>(input_[pos_]))) {
            ++pos_;
        }
    }

    bool parseString(std::string* out, std::string* error) {
        if (!consume('"')) {
            *error = "expected string";
            return false;
        }

        out->clear();
        while (pos_ < input_.size()) {
            char ch = input_[pos_++];
            if (ch == '"') {
                return true;
            }
            if (ch == '\\') {
                // 只实现常用转义，中文等 UTF-8 字节不需要特殊处理，原样保留。
                if (pos_ >= input_.size()) {
                    *error = "invalid escape sequence";
                    return false;
                }
                char escaped = input_[pos_++];
                switch (escaped) {
                    case '"':
                    case '\\':
                    case '/':
                        out->push_back(escaped);
                        break;
                    case 'n':
                        out->push_back('\n');
                        break;
                    case 'r':
                        out->push_back('\r');
                        break;
                    case 't':
                        out->push_back('\t');
                        break;
                    default:
                        *error = "unsupported escape sequence";
                        return false;
                }
            } else {
                out->push_back(ch);
            }
        }

        *error = "unterminated string";
        return false;
    }

    bool parseIntegerToken(std::string* out, std::string* error) {
        size_t start = pos_;
        if (peek() == '-') {
            ++pos_;
        }
        if (pos_ >= input_.size() || !std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
            *error = "expected integer or string value";
            return false;
        }
        while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
            ++pos_;
        }
        out->assign(input_.data() + start, pos_ - start);
        return true;
    }

    const std::string& input_;
    size_t pos_{0};
};

bool parseInt64(const std::unordered_map<std::string, std::string>& fields,
                const std::string& key,
                int64_t* value,
                bool* exists,
                std::string* error) {
    auto it = fields.find(key);
    if (it == fields.end()) {
        *exists = false;
        return true;
    }

    *exists = true;
    char* end = nullptr;
    errno = 0;
    long long parsed = std::strtoll(it->second.c_str(), &end, 10);
    if (errno != 0 || end == it->second.c_str() || *end != '\0') {
        *error = key + " must be integer";
        return false;
    }
    *value = static_cast<int64_t>(parsed);
    return true;
}

} // namespace

ParseResult JsonCodec::parse(const std::string& line) {
    ParseResult result;
    std::unordered_map<std::string, std::string> fields;

    Parser parser(line);
    if (!parser.parseObject(&fields, &result.error)) {
        return result;
    }

    auto typeIt = fields.find("type");
    if (typeIt == fields.end() || typeIt->second.empty()) {
        result.error = "missing type";
        return result;
    }

    result.message.type = typeIt->second;
    if (!parseInt64(fields, "uid", &result.message.uid, &result.message.hasUid, &result.error)) {
        return result;
    }
    if (!parseInt64(fields, "room_id", &result.message.roomId, &result.message.hasRoomId, &result.error)) {
        return result;
    }

    auto contentIt = fields.find("content");
    if (contentIt != fields.end()) {
        result.message.content = contentIt->second;
        result.message.hasContent = true;
    }

    const std::string& type = result.message.type;
    if (type == "join" || type == "quit") {
        if (!result.message.hasUid) {
            result.error = "missing uid";
            return result;
        }
        if (!result.message.hasRoomId) {
            result.error = "missing room_id";
            return result;
        }
    } else if (type == "danmu") {
        if (!result.message.hasUid) {
            result.error = "missing uid";
            return result;
        }
        if (!result.message.hasRoomId) {
            result.error = "missing room_id";
            return result;
        }
        if (!result.message.hasContent) {
            result.error = "missing content";
            return result;
        }
    } else if (type == "heartbeat") {
        if (!result.message.hasUid) {
            result.error = "missing uid";
            return result;
        }
    } else {
        result.error = "unknown message type";
        return result;
    }

    result.ok = true;
    return result;
}

std::string JsonCodec::makeAck(const std::string& type, int code) {
    std::ostringstream os;
    os << "{\"type\":\"" << escapeString(type) << "\",\"code\":" << code << "}\n";
    return os.str();
}

std::string JsonCodec::makeRoomAck(const std::string& type, int code, int64_t roomId) {
    std::ostringstream os;
    os << "{\"type\":\"" << escapeString(type) << "\",\"code\":" << code
       << ",\"room_id\":" << roomId << "}\n";
    return os.str();
}

std::string JsonCodec::makeDanmu(int64_t uid, int64_t roomId, const std::string& content) {
    std::ostringstream os;
    os << "{\"type\":\"danmu\",\"uid\":" << uid << ",\"room_id\":" << roomId
       << ",\"content\":\"" << escapeString(content) << "\"}\n";
    return os.str();
}

std::string JsonCodec::makeError(int code, const std::string& message) {
    std::ostringstream os;
    os << "{\"type\":\"error\",\"code\":" << code
       << ",\"message\":\"" << escapeString(message) << "\"}\n";
    return os.str();
}

std::string JsonCodec::escapeString(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (char ch : value) {
        // 输出 JSON 时只转义会破坏字符串结构的字符，UTF-8 内容原样写出。
        switch (ch) {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped.push_back(ch);
                break;
        }
    }
    return escaped;
}

} // namespace live_server::protocol
