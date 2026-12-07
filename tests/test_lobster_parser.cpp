#include <gtest/gtest.h>

#include <sstream>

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

TEST(LobsterParserTest, R3_ParsesStreamAndCountsSkippedLines) {
  std::istringstream input("34200.000000001,1,1001,100,1500000,1\n"
                           "\n"
                           "broken_line_here\n"
                           "34200.000000002,3,1001,50,1500000,1\n");

  const auto stats = ticker_plant::parse_lobster_stream(input);
  EXPECT_EQ(stats.valid_lines, 2U);
  EXPECT_EQ(stats.skipped_lines, 2U);
  ASSERT_EQ(stats.messages.size(), 2U);
  EXPECT_EQ(stats.messages[0].type, ticker_plant::EventType::Submission);
  EXPECT_EQ(stats.messages[1].type, ticker_plant::EventType::Deletion);
}
