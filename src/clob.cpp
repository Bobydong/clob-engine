#include "clob.hpp"
#include <cassert>
#include <iterator>
#include <limits>
#include <stdexcept>

const clob::Order* clob::order_book::best_order(Side side) const {
    assert(side == Side::BUY || side == Side::SELL);
    if (side == Side::BUY) {
        return bids.empty() ? nullptr : &bids.begin()->second.orders.front();
    }
    return asks.empty() ? nullptr : &asks.begin()->second.orders.front();
}

void clob::order_book::consume_order(OrderId id, Quantity quantity) {
    auto entry = order_map.find(id);
    assert(entry != order_map.end());
    auto order = entry->second;
    assert(quantity > 0 && quantity <= order->size);
    if (quantity == order->size) {
        cancel_order(id);
        return;
    }

    order->size -= quantity;
    if (order->side == Side::BUY) {
        bids.find(order->price)->second.total_quantity -= quantity;
    } 
    else {
        asks.find(order->price)->second.total_quantity -= quantity;
    }
}

clob::Quantity clob::order_book::level_depth(Side side, Price price) const {
    assert(side == Side::BUY || side == Side::SELL);
    Quantity depth = 0;
    if (side == Side::BUY){
        auto level = bids.find(price);
        if (level != bids.end()){
            depth = level->second.total_quantity;
        }
    }
    if (side == Side::SELL){
        auto level = asks.find(price);
        if (level != asks.end()){
            depth = level->second.total_quantity;
        }
    }
    return depth;
}

bool clob::order_book::contains(OrderId id) const {
    return order_map.find(id) != order_map.end();
}

bool clob::order_book::cancel_order(OrderId id) {
    auto entry = order_map.find(id);
    if (entry == order_map.end()) {
        return false;
    }

    OrderLocation loc = entry->second;

    if (loc->side == Side::BUY) {
        auto level = bids.find(loc->price);
        level->second.total_quantity -= loc->size;
        level->second.orders.erase(loc);
        if (level->second.orders.empty()) {
            bids.erase(level);
        }
    } 
    else {
        auto level = asks.find(loc->price);
        level->second.total_quantity -= loc->size;
        level->second.orders.erase(loc);
        if (level->second.orders.empty()) {
            asks.erase(level);
        }
    }
    order_map.erase(entry);
    return true;
}

void clob::order_book::add_order(Order order) {
    assert(order.side == Side::BUY || order.side == Side::SELL);
    assert(order.size > 0);

    // Claim the ID once; roll it back if price-level or list insertion fails.
    auto [entry, inserted] = order_map.try_emplace(order.id);
    if (!inserted) {
        throw std::invalid_argument("Order ID is already active");
    }
    try {
        auto insert = [&](auto& levels) {
            auto [level, created] = levels.try_emplace(order.price);
            try {
                auto& value = level->second;
                if (order.size > std::numeric_limits<Quantity>::max() - value.total_quantity) {
                    throw std::overflow_error("Price-level quantity overflow");
                }
                value.orders.push_back(order);
                entry->second = std::prev(value.orders.end());
                value.total_quantity += order.size;
            } catch (...) {
                if (created) {
                    levels.erase(level);
                }
                throw;
            }
        };
        if (order.side == Side::BUY) {
            insert(bids);
        } else {
            insert(asks);
        }
    } catch (...) {
        order_map.erase(entry);
        throw;
    }
}
