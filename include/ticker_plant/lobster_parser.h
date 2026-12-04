#pragma once

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string_view>
#include <vector>

#include "ticker_plant/message.h"

namespace ticker_plant {

std::optional<Message> parse_lobster_line(std::string_view line);
inline constexpr std::int64_t kMaxOrderPriceScaled = 1'000'000'000'000LL;

struct ParseStats {
  std::vector<Message> messages;
  std::size_t valid_lines{0};
  std::size_t skipped_lines{0};
};

ParseStats parse_lobster_stream(std::istream& input);

}  // namespace ticker_plant
