#include "me.hpp"
#include <algorithm>
#include <stdexcept>

std::vector<clob::Trade> clob::MatchingEngine::add_order(const Order& order) {
    if (order.side != Side::BUY && order.side != Side::SELL) {
        throw std::invalid_argument("Invalid order side");
    }
    if (order.size <= 0) {
        throw std::invalid_argument("Order size must be positive");
    }
    if (book.contains(order.id)) {
        throw std::invalid_argument("Order ID is already active");
    }

    std::vector<Trade> trades;
    Order incoming = order;
    Side opposite = order.side == Side::BUY ? Side::SELL : Side::BUY;

    while (incoming.size > 0) {
        const Order* resting = book.best_order(opposite);
        if (resting == nullptr) {
            break;
        }
        if (incoming.side == Side::BUY && incoming.price < resting->price) {
            break;
        }
        if (incoming.side == Side::SELL && incoming.price > resting->price) {
            break;
        }

        Quantity quantity = std::min(incoming.size, resting->size);
        trades.push_back({resting->id, incoming.id, resting->price, quantity, ++trade_sequence});
        book.consume_order(resting->id, quantity);
        incoming.size -= quantity;
    }

    if (incoming.size > 0) {
        // In an uncrossed book, an existing same-side level at this limit
        // prevents crossing. Therefore depth overflow cannot follow any fills.
        book.add_order(incoming);
    }
    return trades;
}

bool clob::MatchingEngine::cancel_order(OrderId id) {
    return book.cancel_order(id);
}

const clob::Order* clob::MatchingEngine::best_order(Side side) const {
    return book.best_order(side);
}
