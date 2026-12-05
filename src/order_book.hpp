#pragma once

#include "ticker_plant/message.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace ticker_plant {

struct ActiveOrder {
  int direction{};
  int64_t price_scaled{};
  uint64_t size{};
};

struct MarketEvent {
  int event_type{};
  uint64_t order_id{};
  int direction{};
  int64_t price_scaled{};
  uint64_t size{};
};

struct PriceLevel {
  int64_t price_scaled{};
  uint64_t size{};
};

class OrderBook {
public:
  OrderBook();
  ~OrderBook();

  OrderBook(const OrderBook&) = delete;
  OrderBook& operator=(const OrderBook&) = delete;

  OrderBook(OrderBook&&) noexcept;
  OrderBook& operator=(OrderBook&&) noexcept;

  void handle_event(const MarketEvent& ev);
  void handle_event(const Message& msg);

  void on_submission(uint64_t order_id, int direction, int64_t price_scaled, uint64_t size);
  void on_cancellation(uint64_t order_id, uint64_t cancel_size);
  void on_deletion(uint64_t order_id);
  void on_execution(uint64_t order_id, uint64_t exec_size);

  std::optional<PriceLevel> best_bid() const;
  std::optional<PriceLevel> best_ask() const;

  std::optional<int64_t> spread() const;
  std::optional<double> imbalance() const;
  std::optional<double> microprice() const;
  std::optional<double> mid_price() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ticker_plant