#include "order_book.hpp"
#include "ticker_plant/message.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <vector>

namespace {

struct BenchEvent {
  int event_type{0};
  std::uint64_t order_id{0};
  int direction{0};
  std::int64_t price_scaled{0};
  std::uint64_t size{0};
};

struct VectorLevel {
  std::int64_t price_scaled{};
  std::uint64_t size{};
};

class SortedVectorBook {
 public:
  void apply(const BenchEvent& ev) {
    if (ev.event_type == 1) {
      if (ev.size == 0 || ev.price_scaled <= 0 ||
          ev.size > ticker_plant::kMaxOrderSize ||
          ev.price_scaled > ticker_plant::kMaxOrderPriceScaled ||
          (ev.direction != 1 && ev.direction != -1)) {
        return;
      }
      if (orders_.size() <= ev.order_id) {
        orders_.resize(ev.order_id + 1);
      }
      if (orders_[ev.order_id].active) {
        return;
      }
      orders_[ev.order_id] = ActiveOrder{true, ev.direction, ev.price_scaled, ev.size};
      add_level(ev.direction == 1 ? bids_ : asks_, ev.price_scaled, ev.size);
    } else if (ev.event_type == 2 || ev.event_type == 4) {
      if (ev.size == 0 || ev.order_id >= orders_.size() || !orders_[ev.order_id].active) {
        return;
      }
      auto& ord = orders_[ev.order_id];
      const auto delta = std::min<std::uint64_t>(ev.size, ord.size);
      ord.size -= delta;
      sub_level(ord.direction == 1 ? bids_ : asks_, ord.price_scaled, delta);
      if (ord.size == 0) {
        ord.active = false;
      }
    } else if (ev.event_type == 3) {
      if (ev.order_id >= orders_.size() || !orders_[ev.order_id].active) {
        return;
      }
      const auto ord = orders_[ev.order_id];
      orders_[ev.order_id].active = false;
      sub_level(ord.direction == 1 ? bids_ : asks_, ord.price_scaled, ord.size);
    }
  }

  [[nodiscard]] std::optional<VectorLevel> best_bid() const noexcept {
    if (bids_.empty()) {
      return std::nullopt;
    }
    return bids_.back();
  }

  [[nodiscard]] std::optional<VectorLevel> best_ask() const noexcept {
    if (asks_.empty()) {
      return std::nullopt;
    }
    return asks_.front();
  }

  [[nodiscard]] std::uint64_t depth_volume(std::size_t n) const noexcept {
    std::uint64_t total = 0;
    std::size_t taken = 0;
    for (auto it = bids_.rbegin(); it != bids_.rend() && taken < n; ++it, ++taken) {
      total += it->size;
    }
    taken = 0;
    for (auto it = asks_.begin(); it != asks_.end() && taken < n; ++it, ++taken) {
      total += it->size;
    }
    return total;
  }

 private:
  struct ActiveOrder {
    bool active{false};
    int direction{0};
    std::int64_t price_scaled{0};
    std::uint64_t size{0};
  };

  static void add_level(std::vector<VectorLevel>& side, std::int64_t px, std::uint64_t sz) {
    auto it = std::lower_bound(
        side.begin(), side.end(), px,
        [](const VectorLevel& lvl, std::int64_t target) { return lvl.price_scaled < target; });
    if (it != side.end() && it->price_scaled == px) {
      it->size += sz;
      return;
    }
    side.insert(it, VectorLevel{px, sz});
  }

  static void sub_level(std::vector<VectorLevel>& side, std::int64_t px, std::uint64_t sz) {
    auto it = std::lower_bound(
        side.begin(), side.end(), px,
        [](const VectorLevel& lvl, std::int64_t target) { return lvl.price_scaled < target; });
    if (it == side.end() || it->price_scaled != px) {
      return;
    }
    if (sz >= it->size) {
      side.erase(it);
    } else {
      it->size -= sz;
    }
  }

  std::vector<VectorLevel> bids_;
  std::vector<VectorLevel> asks_;
  std::vector<ActiveOrder> orders_;
};

std::vector<BenchEvent> make_synthetic_stream(std::size_t pairs, std::int64_t levels) {
  std::vector<BenchEvent> evs;
  evs.reserve(pairs * 4);

  const std::int64_t bid_base = 1'000'000;
  const std::int64_t ask_base = bid_base + levels * 100 + 100;

  for (std::size_t i = 1; i <= pairs; ++i) {
    const auto idx = static_cast<std::int64_t>(i);
    const std::int64_t px_bid = bid_base + (idx % levels) * 100;
    const std::int64_t px_ask = ask_base + (idx % levels) * 100;
    const auto bid_id = static_cast<std::uint64_t>(2 * i - 1);
    const auto ask_id = static_cast<std::uint64_t>(2 * i);

    evs.push_back(BenchEvent{1, bid_id, 1, px_bid, 100});
    evs.push_back(BenchEvent{1, ask_id, -1, px_ask, 100});

    if (i > 5) {
      const auto prev_bid_id = static_cast<std::uint64_t>(2 * (i - 5) - 1);
      const auto prev_ask_id = static_cast<std::uint64_t>(2 * (i - 5));
      evs.push_back(BenchEvent{2, prev_bid_id, 1, px_bid, 20});
      evs.push_back(BenchEvent{4, prev_ask_id, -1, px_ask, 30});
    }

    if (i > 10) {
      const auto old_bid_id = static_cast<std::uint64_t>(2 * (i - 10) - 1);
      const std::int64_t old_px_bid =
          bid_base + (static_cast<std::int64_t>(i - 10) % levels) * 100;
      evs.push_back(BenchEvent{3, old_bid_id, 1, old_px_bid, 100});
    }
  }
  return evs;
}

void apply_to_map_book(ticker_plant::OrderBook& book, const BenchEvent& ev) {
  switch (ev.event_type) {
    case 1:
      book.on_submission(ev.order_id, ev.direction, ev.price_scaled, ev.size);
      break;
    case 2:
      book.on_cancellation(ev.order_id, ev.size);
      break;
    case 3:
      book.on_deletion(ev.order_id);
      break;
    case 4:
      book.on_execution(ev.order_id, ev.size);
      break;
    default:
      break;
  }
}

void run_case(const char* label, std::size_t pairs, std::int64_t levels, std::size_t depth_n) {
  const auto evs = make_synthetic_stream(pairs, levels);

  ticker_plant::OrderBook map_book;
  double map_mid_acc = 0.0;
  const auto t0 = std::chrono::steady_clock::now();
  for (const auto& ev : evs) {
    apply_to_map_book(map_book, ev);
    if (const auto m = map_book.mid_price(); m.has_value()) {
      map_mid_acc += *m;
    }
  }
  const auto t1 = std::chrono::steady_clock::now();

  SortedVectorBook vec_book;
  std::uint64_t vec_depth_acc = 0;
  const auto v0 = std::chrono::steady_clock::now();
  for (const auto& ev : evs) {
    vec_book.apply(ev);
    vec_depth_acc += vec_book.depth_volume(depth_n);
  }
  const auto v1 = std::chrono::steady_clock::now();

  const auto map_us =
      std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
  const auto vec_us =
      std::chrono::duration_cast<std::chrono::microseconds>(v1 - v0).count();

  const auto mb = map_book.best_bid();
  const auto ma = map_book.best_ask();
  const auto vb = vec_book.best_bid();
  const auto va = vec_book.best_ask();

  const bool top_match = mb && ma && vb && va &&
                         mb->price_scaled == vb->price_scaled &&
                         mb->size == vb->size &&
                         ma->price_scaled == va->price_scaled &&
                         ma->size == va->size;

  std::cout << "[" << label << "] events=" << evs.size()
            << " | map=" << map_us << " us"
            << " | vector=" << vec_us << " us"
            << " | top_match=" << top_match
            << " | depth_acc=" << vec_depth_acc
            << " | mid_acc=" << map_mid_acc << "\n";
}

}  // namespace

int main() {
  run_case("50_levels_d5", 100'000, 50, 5);
  run_case("5000_levels_d5", 100'000, 5'000, 5);
  return 0;
}