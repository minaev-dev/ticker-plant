#include "order_book.hpp"
#include "ticker_plant/message.h"
#include <limits>

namespace ticker_plant {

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
    case 5:
      // Скрытое исполнение по спецификации LOBSTER не меняет видимую книгу.
      break;
    default:
      break;
  }
}

void OrderBook::handle_event(const Message& msg) {
  const int event_code = static_cast<int>(msg.type);
  if (event_code < 1 || event_code > 7) {
    return;
  }

  MarketEvent ev{
      event_code,
      static_cast<uint64_t>(msg.order_id),
      static_cast<int>(msg.direction),
      msg.price_scaled,
      static_cast<uint64_t>(msg.size),
  };
  handle_event(ev);
}

void OrderBook::on_submission(uint64_t order_id, int direction, int64_t price_scaled,
                              uint64_t size) {
  if (direction != 1 && direction != -1) {
    return;
  }
  if (price_scaled <= 0 || price_scaled > kMaxOrderPriceScaled) {
    return;
  }
  if (size == 0 || size > kMaxOrderSize) {
    return;
  }

  auto [it, inserted] =
      orders_.try_emplace(order_id, ActiveOrder{direction, price_scaled, size});
  if (!inserted) {
    return;
  }

  if (direction == 1) {
    bids_[price_scaled] += size;
  } else {
    asks_[price_scaled] += size;
  }
}

void OrderBook::on_cancellation(uint64_t order_id, uint64_t cancel_size) {
  if (cancel_size == 0) {
    return;
  }

  auto cancel_it = orders_.find(order_id);
  if (cancel_it == orders_.end()) {
    return;
  }

  if (cancel_size >= cancel_it->second.size) {
    on_deletion(order_id);
    return;
  }

  cancel_it->second.size -= cancel_size;

  auto& book_side = (cancel_it->second.direction == 1) ? bids_ : asks_;
  auto lvl_it = book_side.find(cancel_it->second.price_scaled);
  if (lvl_it != book_side.end()) {
    lvl_it->second -= (cancel_size < lvl_it->second) ? cancel_size : lvl_it->second;
    if (lvl_it->second == 0) {
      book_side.erase(lvl_it);
    }
  }
}

void OrderBook::on_deletion(uint64_t order_id) {
  auto deletion_it = orders_.find(order_id);
  if (deletion_it == orders_.end()) {
    return;
  }

  const auto order = deletion_it->second;
  orders_.erase(deletion_it);

  auto& book_side = (order.direction == 1) ? bids_ : asks_;
  auto lvl_it = book_side.find(order.price_scaled);
  if (lvl_it != book_side.end()) {
    lvl_it->second -= (order.size < lvl_it->second) ? order.size : lvl_it->second;
    if (lvl_it->second == 0) {
      book_side.erase(lvl_it);
    }
  }
}

void OrderBook::on_execution(uint64_t order_id, uint64_t exec_size) {
  if (exec_size == 0) {
    return;
  }

  auto exec_it = orders_.find(order_id);
  if (exec_it == orders_.end()) {
    return;
  }

  if (exec_size >= exec_it->second.size) {
    on_deletion(order_id);
    return;
  }

  exec_it->second.size -= exec_size;

  auto& book_side = (exec_it->second.direction == 1) ? bids_ : asks_;
  auto lvl_it = book_side.find(exec_it->second.price_scaled);
  if (lvl_it != book_side.end()) {
    lvl_it->second -= (exec_size < lvl_it->second) ? exec_size : lvl_it->second;
    if (lvl_it->second == 0) {
      book_side.erase(lvl_it);
    }
  }
}

std::optional<PriceLevel> OrderBook::best_bid() const {
  if (bids_.empty()) {
    return std::nullopt;
  }
  const auto it = bids_.rbegin();
  return PriceLevel{it->first, it->second};
}

std::optional<PriceLevel> OrderBook::best_ask() const {
  if (asks_.empty()) {
    return std::nullopt;
  }
  const auto it = asks_.begin();
  return PriceLevel{it->first, it->second};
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

  const double bid_sz = static_cast<double>(bid->size);
  const double ask_sz = static_cast<double>(ask->size);
  const double total_sz = bid_sz + ask_sz;
  if (total_sz <= 0.0) {
    return std::nullopt;
  }

  return (bid_sz - ask_sz) / total_sz;
}

std::optional<double> OrderBook::microprice() const {
  const auto bid = best_bid();
  const auto ask = best_ask();
  if (!bid.has_value() || !ask.has_value()) {
    return std::nullopt;
  }

  const double bid_px = static_cast<double>(bid->price_scaled);
  const double ask_px = static_cast<double>(ask->price_scaled);
  const double bid_sz = static_cast<double>(bid->size);
  const double ask_sz = static_cast<double>(ask->size);
  const double total_sz = bid_sz + ask_sz;
  if (total_sz <= 0.0) {
    return std::nullopt;
  }

  return (ask_px * bid_sz + bid_px * ask_sz) / total_sz;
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