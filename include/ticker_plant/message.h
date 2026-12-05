#pragma once

#include <cstdint>

namespace ticker_plant {
  
inline constexpr std::int64_t kMaxOrderPriceScaled = 1'000'000'000'000LL;
inline constexpr std::uint64_t kMaxOrderSize = 1'000'000'000ULL;

enum class EventType : std::uint8_t {
  Submission = 1,
  Cancellation = 2,
  Deletion = 3,
  ExecutionVisible = 4,
  ExecutionHidden = 5,
  Cross = 6,
  TradingHalt = 7,
};

struct Message {
  std::int64_t time_ns{0};
  EventType type{EventType::Submission};
  std::int64_t order_id{0};
  std::int64_t size{0};
  std::int64_t price_scaled{0};
  std::int8_t direction{0};
};

}  // namespace ticker_plant