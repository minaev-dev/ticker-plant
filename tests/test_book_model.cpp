// Оракул для рефакторинга хранения уровней: сверка OrderBook с наивной моделью.
// Подходит для любой реализации (std::map, sorted vector, ...), использует только публичный API.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <random>
#include <unordered_map>
#include <vector>

#include "order_book.hpp"

namespace {

using ticker_plant::OrderBook;

// Наивная модель: хранит только ордера, уровни каждый раз считает заново.
struct Model {
  struct Order {
    int dir;
    std::int64_t px;
    std::uint64_t sz;
  };
  std::unordered_map<std::uint64_t, Order> orders;

  void submit(std::uint64_t id, int dir, std::int64_t px, std::uint64_t sz) {
    orders.emplace(id, Order{dir, px, sz});
  }
  void reduce(std::uint64_t id,
              std::uint64_t sz) { // и cancel, и execution: то же уменьшение с зажимом
    const auto it = orders.find(id);
    if (it == orders.end())
      return;
    const auto d = std::min(sz, it->second.sz);
    it->second.sz -= d;
    if (it->second.sz == 0)
      orders.erase(it);
  }
  void remove(std::uint64_t id) {
    orders.erase(id);
  }
  std::map<std::int64_t, std::uint64_t> levels(int dir) const {
    std::map<std::int64_t, std::uint64_t> m;
    for (const auto& [id, o] : orders)
      if (o.dir == dir)
        m[o.px] += o.sz;
    return m;
  }
};

} // namespace

TEST(BookModel, MatchesNaiveModelOnRandomOperationsWith60Levels) {
  std::mt19937_64 rng(20261205);
  for (int iter = 0; iter < 300; ++iter) {
    OrderBook book;
    Model model;
    std::uint64_t next_id = 1;
    std::vector<std::uint64_t> ids;
    for (int step = 0; step < 400; ++step) {
      const int r = static_cast<int>(rng() % 10);
      if (r < 3 || ids.empty()) {
        const auto id = next_id++;
        const int dir = (rng() & 1) ? 1 : -1;
        const std::int64_t px = 1000 + static_cast<std::int64_t>(rng() % 60);
        const std::uint64_t sz = 1 + rng() % 50;
        book.on_submission(id, dir, px, sz);
        model.submit(id, dir, px, sz);
        ids.push_back(id);
      } else {
        const auto id = ids[rng() % ids.size()];
        const std::uint64_t sz =
            1 + rng() % 60; // может превышать остаток: проверяем политику зажима
        if (r < 6) {
          book.on_cancellation(id, sz);
          model.reduce(id, sz);
        } else if (r < 8) {
          book.on_execution(id, sz);
          model.reduce(id, sz);
        } else {
          book.on_deletion(id);
          model.remove(id);
        }
      }

      const auto bids = model.levels(1);
      const auto asks = model.levels(-1);
      const auto bb = book.best_bid();
      const auto ba = book.best_ask();
      ASSERT_EQ(bb.has_value(), !bids.empty());
      ASSERT_EQ(ba.has_value(), !asks.empty());
      if (bb) {
        ASSERT_EQ(bb->price_scaled, bids.rbegin()->first);
        ASSERT_EQ(bb->size, bids.rbegin()->second);
      }
      if (ba) {
        ASSERT_EQ(ba->price_scaled, asks.begin()->first);
        ASSERT_EQ(ba->size, asks.begin()->second);
      }
      EXPECT_EQ(book.stats().invariant_violations, 0ULL);
    }
  }
}

// Порядок уровней: вставляем 100 цен в перемешанном порядке, затем по одному снимаем лучший и
// проверяем, что следующим лучшим становится ровно соседняя цена (ловит ошибки порядка, вставки и
// стирания в векторе).
TEST(BookModel, RemovingBestRevealsNeighbourLevelOnBothSides) {
  std::mt19937_64 rng(7);
  std::vector<std::int64_t> prices;
  for (std::int64_t p = 1000; p < 1100; ++p)
    prices.push_back(p);
  std::shuffle(prices.begin(), prices.end(), rng);

  OrderBook book;
  std::unordered_map<std::int64_t, std::uint64_t> bid_id, ask_id;
  std::uint64_t id = 1;
  for (const auto p : prices) {
    bid_id[p] = id;
    book.on_submission(id++, 1, p, static_cast<std::uint64_t>(p - 999));
    ask_id[p] = id;
    book.on_submission(id++, -1, p + 1000, static_cast<std::uint64_t>(p - 999));
  }

  for (std::int64_t p = 1099; p >= 1000; --p) { // лучший bid — самая высокая цена
    ASSERT_TRUE(book.best_bid().has_value());
    ASSERT_EQ(book.best_bid()->price_scaled, p);
    ASSERT_EQ(book.best_bid()->size, static_cast<std::uint64_t>(p - 999));
    book.on_deletion(bid_id[p]);
  }
  EXPECT_FALSE(book.best_bid().has_value());

  for (std::int64_t p = 1000; p < 1100; ++p) { // лучший ask — самая низкая цена
    ASSERT_TRUE(book.best_ask().has_value());
    ASSERT_EQ(book.best_ask()->price_scaled, p + 1000);
    ASSERT_EQ(book.best_ask()->size, static_cast<std::uint64_t>(p - 999));
    book.on_deletion(ask_id[p]);
  }
  EXPECT_FALSE(book.best_ask().has_value());
  EXPECT_EQ(book.stats().invariant_violations, 0ULL);
}
