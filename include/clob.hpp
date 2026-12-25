#pragma once
#include "types.hpp"
#include <functional>
#include <list>
#include <map>
#include <unordered_map>


namespace clob{

class order_book {
private:
    std::map<Price, PriceLevel, std::greater<Price>> bids;
    std::map<Price, PriceLevel> asks;
    std::unordered_map<OrderId, OrderLocation> order_map;

public:
    order_book() = default;
    order_book(const order_book&) = delete;
    order_book& operator=(const order_book&) = delete;

    const Order* best_order(Side side) const;
    void consume_order(OrderId id, Quantity quantity);
    bool contains(OrderId id) const;
    bool cancel_order(OrderId id);
    void add_order(Order order);
    Quantity level_depth(Side side, Price price) const;
};
}
