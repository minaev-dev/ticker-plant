#include "order_book.hpp"
#include "ticker_plant/lobster_parser.h"

#include <fstream>
#include <iostream>
#include <string>

namespace {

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
  if (const auto mid = book.mid_price(); mid.has_value()) {
    std::cout << "Mid-price: " << *mid << "\n";
  }
  if (const auto imb = book.imbalance(); imb.has_value()) {
    std::cout << "Imbalance: " << *imb << "\n";
  }
  if (const auto mp = book.microprice(); mp.has_value()) {
    std::cout << "Microprice: " << *mp << "\n";
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  ticker_plant::ParseStats stats;

  if (argc > 1) {
    const std::string path = argv[1];
    std::ifstream input(path);
    if (!input.is_open()) {
      std::cerr << "Failed to open file: " << path << "\n";
      return 1;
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