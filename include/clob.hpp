#pragma once
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>



namespace clob{

using Price = std::int64_t; 
using OrderId = std::uint64_t;
using Quantity = std::int64_t;

enum class Side {BUY, SELL};

struct Order{
    Price price;
    OrderId id;
    Quantity size;
    Side side;
};

struct PriceLevel {
    std::list<Order> orders;
    Quantity total_quantity = 0;
};
using OrderLocation = std::list<Order>::iterator;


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

    bool cancel_order(OrderId id);
    // Requires a valid side, positive size, unused ID, and a total that fits Quantity.
    void add_order(Order order);
    // Returns zero when the requested level does not exist.
    Quantity level_depth(Side side, Price price) const;
};
}
