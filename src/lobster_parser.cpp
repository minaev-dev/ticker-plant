#include "ticker_plant/lobster_parser.h"

#include <charconv>
#include <cstdint>
#include <istream>
#include <string>
#include <string_view>
#include <utility>

namespace ticker_plant {
namespace {

constexpr std::int64_t kPriceScale = 10000;
constexpr std::int64_t kNsPerSecond = 1'000'000'000LL;

std::string_view trim_cr(std::string_view sv) noexcept {
  if (!sv.empty() && sv.back() == '\r') {
    sv.remove_suffix(1);
  }
  return sv;
}

template <typename IntT>
bool parse_int(std::string_view sv, IntT& out) noexcept {
  if (sv.empty()) {
    return false;
  }
  IntT value{};
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
  if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
    return false;
  }
  out = value;
  return true;
}

bool parse_time_ns(std::string_view sv, std::int64_t& out_ns) noexcept {
  if (sv.empty()) {
    return false;
  }
  const auto dot_pos = sv.find('.');
  if (dot_pos == std::string_view::npos) {
    std::int64_t sec = 0;
    if (!parse_int(sv, sec) || sec < 0) {
      return false;
    }
    out_ns = sec * kNsPerSecond;
    return true;
  }

  const std::string_view sec_part = sv.substr(0, dot_pos);
  const std::string_view frac_part = sv.substr(dot_pos + 1);
  if (sec_part.empty() || frac_part.empty()) {
    return false;
  }

  std::int64_t sec = 0;
  if (!parse_int(sec_part, sec) || sec < 0) {
    return false;
  }

  std::int64_t frac_ns = 0;
  std::int64_t factor = kNsPerSecond;
  for (std::size_t i = 0; i < frac_part.size(); ++i) {
    const char ch = frac_part[i];
    if (ch < '0' || ch > '9') {
      return false;
    }
    if (i < 9) {
      factor /= 10;
      frac_ns += static_cast<std::int64_t>(ch - '0') * factor;
    }
  }

  out_ns = sec * kNsPerSecond + frac_ns;
  return true;
}

bool parse_price_scaled(std::string_view sv, std::int64_t& out_scaled) noexcept {
  if (sv.empty()) {
    return false;
  }
  const auto dot_pos = sv.find('.');
  if (dot_pos == std::string_view::npos) {
    return parse_int(sv, out_scaled);
  }

  const std::string_view whole_part = sv.substr(0, dot_pos);
  const std::string_view frac_part = sv.substr(dot_pos + 1);
  if (whole_part.empty() || frac_part.empty()) {
    return false;
  }

  std::int64_t whole = 0;
  if (!parse_int(whole_part, whole)) {
    return false;
  }

  std::int64_t frac_scaled = 0;
  std::int64_t factor = kPriceScale;
  for (std::size_t i = 0; i < frac_part.size(); ++i) {
    const char ch = frac_part[i];
    if (ch < '0' || ch > '9') {
      return false;
    }
    if (i < 4) {
      factor /= 10;
      frac_scaled += static_cast<std::int64_t>(ch - '0') * factor;
    }
  }

  const std::int64_t sign = (whole < 0 || whole_part.front() == '-') ? -1 : 1;
  out_scaled = whole * kPriceScale + sign * frac_scaled;
  return true;
}

}  // namespace

std::optional<Message> parse_lobster_line(std::string_view line) {
  line = trim_cr(line);
  if (line.empty()) {
    return std::nullopt;
  }

  std::string_view fields[6]{};
  std::size_t count = 0;
  std::size_t start = 0;

  while (count < 6) {
    const auto comma = line.find(',', start);
    if (comma == std::string_view::npos) {
      fields[count++] = line.substr(start);
      start = line.size();
      break;
    }
    fields[count++] = line.substr(start, comma - start);
    start = comma + 1;
  }

  if (count != 6 || start != line.size()) {
    return std::nullopt;
  }

  Message msg{};
  if (!parse_time_ns(fields[0], msg.time_ns)) {
    return std::nullopt;
  }

  int raw_type = 0;
  if (!parse_int(fields[1], raw_type) || raw_type < 1 || raw_type > 7) {
    return std::nullopt;
  }
  msg.type = static_cast<EventType>(raw_type);

  if (!parse_int(fields[2], msg.order_id)) {
    return std::nullopt;
  }

  if (!parse_int(fields[3], msg.size) || msg.size < 0) {
    return std::nullopt;
  }

  if (!parse_price_scaled(fields[4], msg.price_scaled)) {
    return std::nullopt;
  }

  int raw_dir = 0;
  if (!parse_int(fields[5], raw_dir) || (raw_dir != 1 && raw_dir != -1)) {
    return std::nullopt;
  }
  msg.direction = static_cast<std::int8_t>(raw_dir);

  return msg;
}

ParseStats parse_lobster_stream(std::istream& input) {
  ParseStats stats{};
  std::string line;

  while (std::getline(input, line)) {
    auto msg = parse_lobster_line(line);
    if (msg.has_value()) {
      stats.messages.push_back(std::move(*msg));
      ++stats.valid_lines;
    } else {
      ++stats.skipped_lines;
    }
  }

  return stats;
}

}  // namespace ticker_plant
