#include "live_server/protocol/JsonCodec.h"

#include <gtest/gtest.h>

using live_server::protocol::JsonCodec;

TEST(JsonCodecTest, ParseJoin) {
    auto result = JsonCodec::parse(R"({"type":"join","uid":1001,"room_id":888})");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.message.type, "join");
    EXPECT_EQ(result.message.uid, 1001);
    EXPECT_EQ(result.message.roomId, 888);
}

TEST(JsonCodecTest, ParseDanmuWithChineseSpacesAndPunctuation) {
    auto result = JsonCodec::parse(R"({"type":"danmu","uid":1001,"room_id":888,"content":"主播 666！nice, ok"})");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.message.type, "danmu");
    EXPECT_EQ(result.message.content, "主播 666！nice, ok");
}

TEST(JsonCodecTest, ParseHeartbeat) {
    auto result = JsonCodec::parse(R"({"type":"heartbeat","uid":1001})");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.message.type, "heartbeat");
    EXPECT_EQ(result.message.uid, 1001);
}

TEST(JsonCodecTest, MissingTypeFails) {
    auto result = JsonCodec::parse(R"({"uid":1001,"room_id":888})");
    EXPECT_FALSE(result.ok);
}

TEST(JsonCodecTest, MissingUidFails) {
    auto result = JsonCodec::parse(R"({"type":"join","room_id":888})");
    EXPECT_FALSE(result.ok);
}

TEST(JsonCodecTest, UnknownTypeFails) {
    auto result = JsonCodec::parse(R"({"type":"gift","uid":1001,"room_id":888})");
    EXPECT_FALSE(result.ok);
}

TEST(JsonCodecTest, InvalidJsonDoesNotCrash) {
    auto result = JsonCodec::parse(R"({"type":"join","uid":)");
    EXPECT_FALSE(result.ok);
}
