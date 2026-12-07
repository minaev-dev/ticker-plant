// Регрессионные тесты на баги из ревью. Используют только текущий публичный API,
// поэтому до исправлений они компилируются и ПАДАЮТ (red), после исправлений должны проходить.
// Добавь файл в ticker_plant_tests (CMake) и запускай, в том числе под
// -fsanitize=address,undefined.
#include <gtest/gtest.h>

#include <string>

#include "order_book.hpp"
#include "ticker_plant/lobster_parser.h"
#include "ticker_plant/message.h"

using ticker_plant::OrderBook;
using ticker_plant::parse_lobster_line;

// ---------- OrderBook: инварианты I1..I3 ----------

TEST(OrderBookRegression, DuplicateOrderIdDoesNotInflateLevel) {
  OrderBook book;
  book.on_submission(1, 1, 1000, 10);
  book.on_submission(1, 1, 1000,
                     10); // дубль id: политика на твой выбор, но уровень не должен стать 20
  ASSERT_TRUE(book.best_bid().has_value());
  EXPECT_EQ(book.best_bid()->size, 10ULL);
  book.on_deletion(1);
  EXPECT_FALSE(book.best_bid().has_value()); // не должно остаться «призрачного» объёма
}

TEST(OrderBookRegression, DuplicateOrderIdAtOtherPriceLeavesNoGhostLevel) {
  OrderBook book;
  book.on_submission(1, 1, 1000, 10);
  book.on_submission(1, 1, 2000, 5);
  book.on_deletion(1);
  EXPECT_FALSE(book.best_bid().has_value());
}

TEST(OrderBookRegression, ZeroSizeSubmissionCreatesNoLevel) {
  OrderBook book;
  book.on_submission(1, 1, 1000, 10);
  book.on_submission(2, 1, 2000, 0);
  ASSERT_TRUE(book.best_bid().has_value());
  EXPECT_EQ(book.best_bid()->price_scaled, 1000); // фантомный 2000x0 не должен стать лучшей ценой
  EXPECT_EQ(book.best_bid()->size, 10ULL);
}

// ---------- Парсер ----------

TEST(ParserRegression, RejectsTrailingComma) {
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,100,1,").has_value());
}

TEST(ParserRegression, RejectsNegativeTime) {
  EXPECT_FALSE(parse_lobster_line("-0.5,1,1,1,100,1").has_value());
  EXPECT_FALSE(parse_lobster_line("-0,1,1,1,100,1").has_value());
}

// Запускать под UBSan: до исправления здесь знаковое переполнение (UB).
TEST(ParserRegression, RejectsTimeOverflow) {
  EXPECT_FALSE(parse_lobster_line("9223372037.0,1,1,1,100,1").has_value());
  EXPECT_FALSE(parse_lobster_line("9223372037,1,1,1,100,1").has_value());
}

TEST(ParserRegression, RejectsPriceOverflow) {
  EXPECT_FALSE(parse_lobster_line("1.0,1,1,1,9223372036854775807.5,1").has_value());
}

// ---------- Страховка от «перелечения»: валидное по-прежнему принимается ----------

TEST(ParserRegression, StillAcceptsValidLines) {
  const auto a = parse_lobster_line("34200.012345678,1,1001,100,1502500,1");
  ASSERT_TRUE(a.has_value());
  EXPECT_EQ(a->time_ns, 34200'012345678LL);
  const auto crlf = parse_lobster_line("34200.001,1,1,50,1000000,1\r");
  EXPECT_TRUE(crlf.has_value());
  const auto one_ns = parse_lobster_line("0.000000001,1,1,1,100,1");
  ASSERT_TRUE(one_ns.has_value());
  EXPECT_EQ(one_ns->time_ns, 1);
}

TEST(OrderBookRegression, TopOfBookMetricsAndOneSidedBook) {
  ticker_plant::OrderBook book;

  // Односторонний стакан: метрики спреда/мида/имбаланса/микропрайса должны быть пустыми
  book.on_submission(1, 1, 1000000, 100);
  EXPECT_FALSE(book.spread().has_value());
  EXPECT_FALSE(book.mid_price().has_value());
  EXPECT_FALSE(book.imbalance().has_value());
  EXPECT_FALSE(book.microprice().has_value());

  // Добавляем ask: bid = 1000000 (size 100), ask = 1000200 (size 300)
  book.on_submission(2, -1, 1000200, 300);

  ASSERT_TRUE(book.spread().has_value());
  EXPECT_EQ(*book.spread(), 200);

  ASSERT_TRUE(book.mid_price().has_value());
  EXPECT_NEAR(*book.mid_price(), 1000100.0, 1e-6);

  // imbalance = (100 - 300) / (100 + 300) = -0.5
  ASSERT_TRUE(book.imbalance().has_value());
  EXPECT_NEAR(*book.imbalance(), -0.5, 1e-9);

  // microprice = (1000200 * 100 + 1000000 * 300) / 400 = 1000050.0
  ASSERT_TRUE(book.microprice().has_value());
  EXPECT_NEAR(*book.microprice(), 1000050.0, 1e-6);

  // Удаляем bid: метрики снова должны вернуться в std::nullopt
  book.on_deletion(1);
  EXPECT_FALSE(book.spread().has_value());
  EXPECT_FALSE(book.mid_price().has_value());
  EXPECT_FALSE(book.imbalance().has_value());
  EXPECT_FALSE(book.microprice().has_value());
}