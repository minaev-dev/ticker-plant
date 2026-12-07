#include <gtest/gtest.h>

#include "order_book.hpp"

using ticker_plant::EventType;
using ticker_plant::Message;
using ticker_plant::OrderBook;

TEST(BookStatsTest, TracksRejectedInputAndDuplicateIds) {
  OrderBook book;

  // Невалидные сабмишены -> rejected_input
  book.on_submission(2, 1, 0, 10);      // нулевая цена
  book.on_submission(3, 5, 1000, 10);   // некорректное направление
  book.on_submission(4, 1, 1000, 0);    // нулевой размер
  EXPECT_EQ(book.stats().rejected_input, 3ULL);

  // Валидный сабмишен + дубликат id -> dup_id
  book.on_submission(1, 1, 1000, 10);
  book.on_submission(1, 1, 1000, 10);
  EXPECT_EQ(book.stats().dup_id, 1ULL);
  ASSERT_TRUE(book.best_bid().has_value());
  EXPECT_EQ(book.best_bid()->size, 10ULL);
  EXPECT_EQ(book.stats().invariant_violations, 0ULL);
}

TEST(BookStatsTest, TracksUnknownIdsOverCancelAndHiddenExecutions) {
  OrderBook book;
  book.on_submission(1, 1, 1000, 10);

  // Неизвестные order_id на cancel / execution / deletion -> unknown_id
  book.on_cancellation(42, 5);
  book.on_execution(42, 5);
  book.on_deletion(42);
  EXPECT_EQ(book.stats().unknown_id, 3ULL);

  // Отмена сверх остатка -> over_cancel, уровень корректно закрывается
  book.on_cancellation(1, 999);
  EXPECT_EQ(book.stats().over_cancel, 1ULL);
  EXPECT_FALSE(book.best_bid().has_value());
  EXPECT_EQ(book.stats().invariant_violations, 0ULL);

  // Скрытое исполнение через Message -> hidden_ignored
  Message hidden{};
  hidden.type = EventType::ExecutionHidden;
  hidden.order_id = 99;
  hidden.direction = 1;
  hidden.price_scaled = 1000;
  hidden.size = 50;
  book.handle_event(hidden);
  EXPECT_EQ(book.stats().hidden_ignored, 1ULL);
  EXPECT_EQ(book.stats().invariant_violations, 0ULL);
}