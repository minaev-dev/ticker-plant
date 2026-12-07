#include "order_book.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace ticker_plant {

struct OrderBook::Impl {
  struct Level {
    int64_t price_scaled{};
    uint64_t size{};
  };

  // bids: по возрастанию цены -> лучший bid в back()
  // asks: по убыванию цены -> лучший ask (минимальная цена) тоже в back()
  std::vector<Level> bids;
  std::vector<Level> asks;
  std::unordered_map<uint64_t, ActiveOrder> orders;
  BookStats stats{};

  template <typename Less>
  static void add_level(std::vector<Level>& side, int64_t price_scaled,
                        uint64_t size, Less less) {
    auto it = std::lower_bound(
        side.begin(), side.end(), price_scaled,
        [&less](const Level& lvl, int64_t target) { return less(lvl.price_scaled, target); });
    if (it != side.end() && it->price_scaled == price_scaled) {
      it->size += size;
      return;
    }
    side.insert(it, Level{price_scaled, size});
  }

  template <typename Less>
  void sub_level(std::vector<Level>& side, int64_t price_scaled,
                 uint64_t size, Less less) {
    auto it = std::lower_bound(
        side.begin(), side.end(), price_scaled,
        [&less](const Level& lvl, int64_t target) { return less(lvl.price_scaled, target); });
    if (it == side.end() || it->price_scaled != price_scaled) {
      ++stats.invariant_violations;
      return;
    }
    if (size > it->size) {
      ++stats.invariant_violations;
      assert(false && "sub_level size exceeds level size");
      side.erase(it);
      return;
    }
    assert(size <= it->size && "sub_level size exceeds level size");
    if (size >= it->size) {
      side.erase(it);
    } else {
      it->size -= size;
    }
  }

  void add_order_level(int direction, int64_t price_scaled, uint64_t size) {
    if (direction == 1) {
      add_level(bids, price_scaled, size,
                [](int64_t a, int64_t b) { return a < b; });
    } else {
      add_level(asks, price_scaled, size,
                [](int64_t a, int64_t b) { return a > b; });
    }
  }

  void sub_order_level(int direction, int64_t price_scaled, uint64_t size) {
    if (direction == 1) {
      sub_level(bids, price_scaled, size,
                [](int64_t a, int64_t b) { return a < b; });
    } else {
      sub_level(asks, price_scaled, size,
                [](int64_t a, int64_t b) { return a > b; });
    }
  }
};

OrderBook::OrderBook() : impl_(std::make_unique<Impl>()) {}

OrderBook::~OrderBook() = default;

const BookStats& OrderBook::stats() const {
  return impl_->stats;
}

void OrderBook::handle_event(const MarketEvent& ev) {
  switch (ev.event_type) {
    case 1:
      on_submission(ev.order_id, ev.direction, ev.price_scaled, ev.size);
      break;
    case 2:
      on_cancellation(ev.order_id, ev.size);
      break;
    case 3:
      on_deletion(ev.order_id);
      break;
    case 4:
      on_execution(ev.order_id, ev.size);
      break;
    default:
      ++impl_->stats.rejected_input;
      break;
  }
}

void OrderBook::handle_event(const Message& msg) {
  switch (msg.type) {
    case EventType::Submission:
      if (msg.size > 0) {
        on_submission(msg.order_id, msg.direction, msg.price_scaled,
                      static_cast<uint64_t>(msg.size));
      } else {
        ++impl_->stats.rejected_input;
      }
      break;
    case EventType::Cancellation:
      if (msg.size > 0) {
        on_cancellation(msg.order_id, static_cast<uint64_t>(msg.size));
      } else {
        ++impl_->stats.rejected_input;
      }
      break;
    case EventType::Deletion:
      on_deletion(msg.order_id);
      break;
    case EventType::ExecutionVisible:
      if (msg.size > 0) {
        on_execution(msg.order_id, static_cast<uint64_t>(msg.size));
      } else {
        ++impl_->stats.rejected_input;
      }
      break;
    case EventType::ExecutionHidden:
      // По спецификации LOBSTER скрытое исполнение видимую книгу ордеров не меняет.
      ++impl_->stats.hidden_ignored;
      break;
    case EventType::Cross:
    case EventType::TradingHalt:
      break;
  }
}

void OrderBook::on_submission(uint64_t order_id, int direction, int64_t price_scaled,
                              uint64_t size) {
  if (size == 0 || price_scaled <= 0 || size > kMaxOrderSize ||
      price_scaled > kMaxOrderPriceScaled || (direction != 1 && direction != -1)) {
    ++impl_->stats.rejected_input;
    return;
  }

  const auto [it, inserted] = impl_->orders.try_emplace(
      order_id, ActiveOrder{direction, price_scaled, size});
  if (!inserted) {
    ++impl_->stats.dup_id;
    return;
  }

  impl_->add_order_level(direction, price_scaled, size);
}

void OrderBook::on_cancellation(uint64_t order_id, uint64_t cancel_size) {
  if (cancel_size == 0) {
    ++impl_->stats.rejected_input;
    return;
  }
  const auto it = impl_->orders.find(order_id);
  if (it == impl_->orders.end()) {
    ++impl_->stats.unknown_id;
    return;
  }

  auto& entry = it->second;
  if (cancel_size > entry.size) {
    ++impl_->stats.over_cancel;
  }
  const uint64_t delta = std::min(cancel_size, entry.size);
  entry.size -= delta;

  impl_->sub_order_level(entry.direction, entry.price_scaled, delta);

  if (entry.size == 0) {
    impl_->orders.erase(it);
  }
}

void OrderBook::on_deletion(uint64_t order_id) {
  const auto it = impl_->orders.find(order_id);
  if (it == impl_->orders.end()) {
    ++impl_->stats.unknown_id;
    return;
  }

  const auto entry = it->second;
  impl_->orders.erase(it);

  impl_->sub_order_level(entry.direction, entry.price_scaled, entry.size);
}

// Видимое исполнение уменьшает остаток заявки и уровень тем же зажимом, что и отмена.
void OrderBook::on_execution(uint64_t order_id, uint64_t exec_size) {
  on_cancellation(order_id, exec_size);
}

std::optional<PriceLevel> OrderBook::best_bid() const {
  if (impl_->bids.empty()) {
    return std::nullopt;
  }
  const auto& lvl = impl_->bids.back();
  return PriceLevel{lvl.price_scaled, lvl.size};
}

std::optional<PriceLevel> OrderBook::best_ask() const {
  if (impl_->asks.empty()) {
    return std::nullopt;
  }
  const auto& lvl = impl_->asks.back();
  return PriceLevel{lvl.price_scaled, lvl.size};
}

std::optional<int64_t> OrderBook::spread() const {
  const auto bid = best_bid();
  const auto ask = best_ask();
  if (!bid.has_value() || !ask.has_value()) {
    return std::nullopt;
  }
  return ask->price_scaled - bid->price_scaled;
}

std::optional<double> OrderBook::imbalance() const {
  const auto bid = best_bid();
  const auto ask = best_ask();
  if (!bid.has_value() || !ask.has_value()) {
    return std::nullopt;
  }
  const double total = static_cast<double>(bid->size) + static_cast<double>(ask->size);
  if (total == 0.0) {
    return std::nullopt;
  }
  return (static_cast<double>(bid->size) - static_cast<double>(ask->size)) / total;
}

std::optional<double> OrderBook::microprice() const {
  const auto bid = best_bid();
  const auto ask = best_ask();
  if (!bid.has_value() || !ask.has_value()) {
    return std::nullopt;
  }
  const double total = static_cast<double>(bid->size) + static_cast<double>(ask->size);
  if (total == 0.0) {
    return std::nullopt;
  }
  return (static_cast<double>(ask->price_scaled) * static_cast<double>(bid->size) +
          static_cast<double>(bid->price_scaled) * static_cast<double>(ask->size)) /
         total;
}

std::optional<double> OrderBook::mid_price() const {
  const auto bid = best_bid();
  const auto ask = best_ask();
  if (!bid.has_value() || !ask.has_value()) {
    return std::nullopt;
  }
  return 0.5 * (static_cast<double>(bid->price_scaled) +
                static_cast<double>(ask->price_scaled));
}

}  // namespace ticker_plant