#include <gtest/gtest.h>

#include "ticker_plant/lobster_parser.h"

TEST(LobsterParserTest, R2_ParsesValidLine) {
  const auto msg = ticker_plant::parse_lobster_line("34200.012345678,1,1001,100,1502500,1");
  ASSERT_TRUE(msg.has_value());
  EXPECT_EQ(msg->time_ns, 34200'012345678LL);
  EXPECT_EQ(msg->type, ticker_plant::EventType::Submission);
  EXPECT_EQ(msg->order_id, 1001);
  EXPECT_EQ(msg->size, 100);
  EXPECT_EQ(msg->price_scaled, 1502500);
  EXPECT_EQ(msg->direction, 1);
}

TEST(LobsterParserTest, R3_RejectsInvalidLines) {
  EXPECT_FALSE(ticker_plant::parse_lobster_line("").has_value());
  EXPECT_FALSE(ticker_plant::parse_lobster_line("1,2,3").has_value());
  EXPECT_FALSE(ticker_plant::parse_lobster_line("1,9,10,50,1000,1").has_value());
  EXPECT_FALSE(ticker_plant::parse_lobster_line("1,1,bad,50,1000,1").has_value());
}
