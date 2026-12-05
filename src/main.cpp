#include "order_book.hpp"
#include "ticker_plant/lobster_parser.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void print_usage(std::string_view prog) {
  std::cout << "Usage: " << prog << " [path/to/lobster.csv]\n"
            << "Reads LOBSTER messages from a file or stdin and prints book summary.\n";
}

void print_book_metrics(const ticker_plant::OrderBook& book) {
  const auto bid = book.best_bid();
  const auto ask = book.best_ask();

  if (bid.has_value()) {
    std::cout << "Best bid: " << bid->price_scaled << " (size " << bid->size << ")\n";
  } else {
    std::cout << "Best bid: none\n";
  }

  if (ask.has_value()) {
    std::cout << "Best ask: " << ask->price_scaled << " (size " << ask->size << ")\n";
  } else {
    std::cout << "Best ask: none\n";
  }

  if (const auto spr = book.spread(); spr.has_value()) {
    std::cout << "Spread: " << *spr << "\n";
  }

  const auto prev_flags = std::cout.flags();
  const auto prev_precision = std::cout.precision();
  std::cout << std::fixed << std::setprecision(4);
  if (const auto mid = book.mid_price(); mid.has_value()) {
    std::cout << "Mid-price: " << *mid << "\n";
  }
  if (const auto imb = book.imbalance(); imb.has_value()) {
    std::cout << "Imbalance: " << *imb << "\n";
  }
  if (const auto mp = book.microprice(); mp.has_value()) {
    std::cout << "Microprice: " << *mp << "\n";
  }
  std::cout.flags(prev_flags);
  std::cout.precision(prev_precision);
}

}  // namespace

int main(int argc, char* argv[]) {
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  const std::string_view prog_name =
      (argc > 0 && argv[0] != nullptr) ? argv[0] : "ticker_plant_app";

  if (argc > 1) {
    const std::string_view arg1 = argv[1];
    if (arg1 == "-h" || arg1 == "--help") {
      print_usage(prog_name);
      return 0;
    }
  }

  ticker_plant::ParseStats stats;

  if (argc > 1) {
    const std::string path = argv[1];
    std::ifstream input(path);
    if (!input.is_open()) {
      std::cerr << "Failed to open file: " << path << "\n";
      return 1;
    }

    std::error_code ec;
    const auto file_sz = std::filesystem::file_size(path, ec);
    if (!ec && file_sz > 0) {
      const auto est_lines = static_cast<std::size_t>(
          std::min<std::uintmax_t>(file_sz / 35 + 1, 10'000'000ULL));
      stats.messages.reserve(est_lines);
    }

    stats = ticker_plant::parse_lobster_stream(input);
  } else {
    stats = ticker_plant::parse_lobster_stream(std::cin);
  }

  ticker_plant::OrderBook book;
  for (const auto& msg : stats.messages) {
    book.handle_event(msg);
  }

  std::cout << "Valid lines: " << stats.valid_lines
            << ", skipped lines: " << stats.skipped_lines
            << ", events applied: " << stats.messages.size() << "\n";
  print_book_metrics(book);

  return 0;
}