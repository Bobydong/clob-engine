#include "clob.hpp"
#include <iterator>

const clob::Order* clob::order_book::best_order(Side side) const {
    if (side == Side::BUY) {
        return bids.empty() ? nullptr : &bids.begin()->second.orders.front();
    }
    return asks.empty() ? nullptr : &asks.begin()->second.orders.front();
}

void clob::order_book::consume_order(OrderId id, Quantity quantity) {
    auto order = order_map.find(id)->second;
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

std::optional<clob::Price> clob::order_book::best_ask() const {
    if (asks.empty()) {
        return std::nullopt;
    }
    return asks.begin()->first;
}

std::optional<clob::Price> clob::order_book::best_bid() const {
    if (bids.empty()) {
        return std::nullopt;
    }
    return bids.begin()->first;
}

clob::Quantity clob::order_book::level_depth(Side side, Price price) const {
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
    PriceLevel& level = order.side == Side::BUY ? bids[order.price] : asks[order.price];
    level.orders.push_back(order);
    level.total_quantity += order.size;
    order_map.emplace(order.id, std::prev(level.orders.end()));
}
