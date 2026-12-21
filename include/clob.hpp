#pragma once
#include "types.hpp"
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>


namespace clob{

class order_book {
private:
    std::map<Price, PriceLevel, std::greater<Price>> bids;
    std::map<Price, PriceLevel> asks;

    std::unordered_map<OrderId, OrderLocation> order_map;

public:
    order_book() = default;
    // The index stores iterators into this book's lists and cannot be copied.
    order_book(const order_book&) = delete;
    order_book& operator=(const order_book&) = delete;

    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;
    // Oldest order at the best price on this side, or nullptr if empty.
    const Order* best_order(Side side) const;

    // Requires an existing ID and a positive quantity no greater than its size.
    void consume_order(OrderId id, Quantity quantity);

    bool cancel_order(OrderId id);
    // Requires a valid side, positive size, unused ID, and a total that fits Quantity.
    void add_order(Order order);
    // Returns zero when the requested level does not exist.
    Quantity level_depth(Side side, Price price) const;
};
}
