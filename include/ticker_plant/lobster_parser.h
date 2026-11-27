#pragma once

#include <optional>
#include <string_view>

#include "ticker_plant/message.h"

namespace ticker_plant {

std::optional<Message> parse_lobster_line(std::string_view line);

}  // namespace ticker_plant
