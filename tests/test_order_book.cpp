#include <gtest/gtest.h>

#include "order_book.hpp"

TEST(OrderBookTest, EmptyBookReturnsNulloptMetrics) {
  ticker_plant::OrderBook book;
  EXPECT_FALSE(book.best_bid().has_value());
  EXPECT_FALSE(book.best_ask().has_value());
  EXPECT_FALSE(book.spread().has_value());
  EXPECT_FALSE(book.mid_price().has_value());
  EXPECT_FALSE(book.imbalance().has_value());
  EXPECT_FALSE(book.microprice().has_value());
}

TEST(OrderBookTest, CalculatesIndicatorsOnKnownExample) {
  ticker_plant::OrderBook book;
  // Bid: price 1000000, size 60; Ask: price 1000200, size 40
  book.handle_event(ticker_plant::MarketEvent{1, 1, 1, 1000000, 60});
  book.handle_event(ticker_plant::MarketEvent{1, 2, -1, 1000200, 40});

  ASSERT_TRUE(book.best_bid().has_value());
  ASSERT_TRUE(book.best_ask().has_value());
  EXPECT_EQ(book.best_bid()->price_scaled, 1000000);
  EXPECT_EQ(book.best_bid()->size, 60ULL);
  EXPECT_EQ(book.best_ask()->price_scaled, 1000200);
  EXPECT_EQ(book.best_ask()->size, 40ULL);

  ASSERT_TRUE(book.spread().has_value());
  EXPECT_EQ(*book.spread(), 200);

  ASSERT_TRUE(book.mid_price().has_value());
  EXPECT_DOUBLE_EQ(*book.mid_price(), 1000100.0);

  ASSERT_TRUE(book.imbalance().has_value());
  EXPECT_DOUBLE_EQ(*book.imbalance(), 0.2);  // (60 - 40) / 100

  ASSERT_TRUE(book.microprice().has_value());
  // (1000200 * 60 + 1000000 * 40) / 100 = 1000120.0
  EXPECT_DOUBLE_EQ(*book.microprice(), 1000120.0);
}