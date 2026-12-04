// Недостающие сценарии после коммита e9e665c.
// Ожидание на текущем коде: всё зелёное, КРОМЕ двух тестов, помеченных [RED] — они фиксируют дыры, найденные в ревью.
#include <gtest/gtest.h>

#include <sstream>

#include "order_book.hpp"
#include "ticker_plant/lobster_parser.h"

using ticker_plant::EventType;
using ticker_plant::kMaxOrderPriceScaled;
using ticker_plant::Message;
using ticker_plant::OrderBook;
using ticker_plant::parse_lobster_line;
using ticker_plant::parse_lobster_stream;

// ---------- Исполнение / отмена / удаление ----------

TEST(BookSemantics, PartialCancelKeepsOrderAndLevel) {
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);
  b.on_cancellation(1, 4);
  ASSERT_TRUE(b.best_bid().has_value());
  EXPECT_EQ(b.best_bid()->size, 6ULL);
  b.on_deletion(1);  // удаляется остаток (6), а не исходные 10
  EXPECT_FALSE(b.best_bid().has_value());
}

TEST(BookSemantics, TwoOrdersAtSameLevelAggregateAndShrinkIndependently) {
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);
  b.on_submission(2, 1, 1000, 5);
  ASSERT_TRUE(b.best_bid().has_value());
  EXPECT_EQ(b.best_bid()->size, 15ULL);
  b.on_deletion(1);
  ASSERT_TRUE(b.best_bid().has_value());  // уровень НЕ схлопнулся: второй ордер жив
  EXPECT_EQ(b.best_bid()->size, 5ULL);
  b.on_deletion(2);
  EXPECT_FALSE(b.best_bid().has_value());
}

TEST(BookSemantics, ExecutionBeyondRemainingIsClampedAndRemovesOrder) {
  // Фиксирует ТЕКУЩУЮ политику (clamp). Если решишь считать это аномалией — меняй тест вместе с кодом.
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);
  b.on_execution(1, 999);
  EXPECT_FALSE(b.best_bid().has_value());
}

TEST(BookSemantics, UnknownIdsAreIgnoredAndDoNotTouchOtherOrders) {
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);
  b.on_cancellation(42, 1);
  b.on_execution(42, 1);
  b.on_deletion(42);
  ASSERT_TRUE(b.best_bid().has_value());
  EXPECT_EQ(b.best_bid()->size, 10ULL);
}

TEST(BookSemantics, IdCanBeReusedAfterFullRemoval) {
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);
  b.on_deletion(1);
  b.on_submission(1, 1, 1500, 7);  // это НЕ дубль: прежний ордер снят
  ASSERT_TRUE(b.best_bid().has_value());
  EXPECT_EQ(b.best_bid()->price_scaled, 1500);
  EXPECT_EQ(b.best_bid()->size, 7ULL);
}

TEST(BookSemantics, ExecutionUsesRestingOrderSideNotMessageDirection) {
  OrderBook b;
  b.on_submission(1, 1, 1000, 10);   // bid
  b.on_submission(2, -1, 1010, 10);  // ask
  Message m{};
  m.type = EventType::ExecutionVisible;
  m.order_id = 2;
  m.size = 4;
  m.direction = 1;  // «неправильная» сторона в сообщении: книга должна верить стоящему ордеру
  b.handle_event(m);
  EXPECT_EQ(b.best_bid()->size, 10ULL);
  EXPECT_EQ(b.best_ask()->size, 6ULL);
}

// [RED] type 5 — скрытое исполнение; по описанию LOBSTER оно не меняет видимую книгу.
// Сейчас handle_event отправляет 4 и 5 в один on_execution(order_id) и уменьшает видимый ордер с тем же id.
TEST(BookSemantics, HiddenExecutionDoesNotTouchVisibleBook) {
  OrderBook b;
  b.on_submission(7, 1, 1000, 10);
  Message m{};
  m.type = EventType::ExecutionHidden;
  m.order_id = 7;
  m.size = 4;
  m.direction = 1;
  b.handle_event(m);
  ASSERT_TRUE(b.best_bid().has_value());
  EXPECT_EQ(b.best_bid()->size, 10ULL);
}

// ---------- Сквозной прогон потока ----------

TEST(Pipeline, StreamWithJunkCrlfAndNoTrailingNewlineProducesExpectedBook) {
  std::istringstream in(
      "34200.001,1,1,50,1000000,1\r\n"   // bid id1 50@1000000
      "34200.002,1,2,40,1000200,-1\n"    // ask id2 40@1000200
      "garbage line\n"                   // пропускается парсером
      "34200.003,1,3,0,1000100,1\n"      // парсер: валидна; книга: игнорирует (size == 0)
      "34200.004,2,1,20,1000000,1\n"     // cancel 20 у id1 -> 30
      "34200.005,4,2,15,1000200,-1");    // execution 15 у id2 -> 25, без \n в конце
  const auto st = parse_lobster_stream(in);
  EXPECT_EQ(st.valid_lines, 5U);
  EXPECT_EQ(st.skipped_lines, 1U);
  OrderBook b;
  for (const auto& m : st.messages) b.handle_event(m);
  ASSERT_TRUE(b.best_bid().has_value());
  ASSERT_TRUE(b.best_ask().has_value());
  EXPECT_EQ(b.best_bid()->price_scaled, 1000000);
  EXPECT_EQ(b.best_bid()->size, 30ULL);
  EXPECT_EQ(b.best_ask()->price_scaled, 1000200);
  EXPECT_EQ(b.best_ask()->size, 25ULL);
  EXPECT_EQ(*b.spread(), 200);
}

// ---------- Границы новых проверок ----------

TEST(ParserBoundaries, TimeLimitIsExactlyInt64MaxNanoseconds) {
  const auto ok = parse_lobster_line("9223372036.854775807,1,1,1,100,1");
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(ok->time_ns, 9223372036854775807LL);
  EXPECT_FALSE(parse_lobster_line("9223372036.854775808,1,1,1,100,1").has_value());
}

TEST(ParserBoundaries, OrderPriceCeilingAndZeroAreEnforced) {
  const auto max_ok = parse_lobster_line("1.0,1,1,1,1000000000000,1");
  ASSERT_TRUE(max_ok.has_value());
  EXPECT_EQ(max_ok->price_scaled, kMaxOrderPriceScaled);

  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,1000000000001,1").has_value());
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,0,1").has_value());
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,922337203685477.5808,1").has_value());
}

TEST(ParserBoundaries, ExtremePriceIsRejectedForOrderEvents) {
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,9223372036854775807,1").has_value());
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,-9223372036854775808,1").has_value());
}

TEST(ParserBoundaries, TradingHaltType7IsAccepted) {
  const auto halt = parse_lobster_line("34200.0,7,0,0,-1,-1");
  ASSERT_TRUE(halt.has_value());
  EXPECT_EQ(halt->type, EventType::TradingHalt);
}

TEST(BookSemantics, OutOfRangePricesAreRejectedAtBookBoundary) {
  OrderBook b;
  b.on_submission(1, 1, 0, 10);
  b.on_submission(2, 1, -5, 10);
  b.on_submission(3, 1, kMaxOrderPriceScaled + 1, 10);
  b.on_submission(4, -1, std::numeric_limits<std::int64_t>::max(), 10);
  b.on_submission(5, -1, std::numeric_limits<std::int64_t>::min(), 10);
  EXPECT_FALSE(b.best_bid().has_value());
  EXPECT_FALSE(b.best_ask().has_value());

  b.on_submission(6, 1, 1, 1);
  b.on_submission(7, -1, kMaxOrderPriceScaled, 1);
  ASSERT_TRUE(b.spread().has_value());
  EXPECT_EQ(*b.spread(), kMaxOrderPriceScaled - 1);
}