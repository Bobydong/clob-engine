#include "me.hpp"
#include <algorithm>

std::vector<clob::Trade> clob::MatchingEngine::add_order(const Order& order) {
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
        book.add_order(incoming);
    }
    return trades;
}

bool clob::MatchingEngine::cancel_order(OrderId id) {
    return book.cancel_order(id);
}

std::optional<clob::Price> clob::MatchingEngine::best_bid() const {
    return book.best_bid();
}

std::optional<clob::Price> clob::MatchingEngine::best_ask() const {
    return book.best_ask();
}
