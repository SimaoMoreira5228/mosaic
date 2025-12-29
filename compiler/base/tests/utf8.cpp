#include <gtest/gtest.h>

#include "utf8.hpp"

namespace mosaic::base {

TEST(Utf8, AcceptsValidSequences) {
    EXPECT_TRUE(is_valid_utf8(""));
    EXPECT_TRUE(is_valid_utf8("plain ascii"));
    EXPECT_TRUE(is_valid_utf8("caf\xC3\xA9"));
    EXPECT_TRUE(is_valid_utf8("\xE2\x82\xAC"));
    EXPECT_TRUE(is_valid_utf8("\xF0\x9F\x98\x80"));
    EXPECT_TRUE(is_valid_utf8("\xF4\x8F\xBF\xBF"));
}

TEST(Utf8, RejectsMalformedSequences) {
    EXPECT_FALSE(is_valid_utf8("\x80"));
    EXPECT_FALSE(is_valid_utf8("\xC3"));
    EXPECT_FALSE(is_valid_utf8("\xC0\xAF"));
    EXPECT_FALSE(is_valid_utf8("\xE0\x80\xAF"));
    EXPECT_FALSE(is_valid_utf8("\xED\xA0\x80"));
    EXPECT_FALSE(is_valid_utf8("\xF4\x90\x80\x80"));
    EXPECT_FALSE(is_valid_utf8("\xF8\x88\x80\x80\x80"));
    EXPECT_FALSE(is_valid_utf8("a\xE2\x82"));
}

TEST(Utf8, SequenceLengthFollowsLeadByte) {
    EXPECT_EQ(utf8_sequence_length('a'), 1U);
    EXPECT_EQ(utf8_sequence_length(0xC3U), 2U);
    EXPECT_EQ(utf8_sequence_length(0xE2U), 3U);
    EXPECT_EQ(utf8_sequence_length(0xF0U), 4U);
    EXPECT_EQ(utf8_sequence_length(0x80U), 0U);
    EXPECT_EQ(utf8_sequence_length(0xFFU), 0U);
}

}
