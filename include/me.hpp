#pragma once
#include "clob.hpp"
#include "types.hpp"
#include <optional>
#include <vector>


namespace clob {
class MatchingEngine {
private:
    order_book book;
    Timestamp trade_sequence = 0;
public:
    // Requires valid orders with unused IDs, positive sizes, and totals that fit Quantity.
    std::vector<Trade> add_order(const Order& order);
    bool cancel_order(OrderId id);
    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;
};
} 
