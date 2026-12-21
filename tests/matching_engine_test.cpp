#include "me.hpp"
#include <cassert>

int main() {
    using namespace clob;

    // Consume maintains depth and FIFO position through a partial fill.
    order_book book;
    book.add_order({100, 1, 5, Side::BUY});
    book.add_order({100, 2, 3, Side::BUY});
    book.consume_order(1, 2);
    assert(book.level_depth(Side::BUY, 100) == 6);
    assert(book.best_order(Side::BUY)->id == 1);
    assert(book.best_order(Side::BUY)->size == 3);
    book.consume_order(1, 3);
    assert(book.best_order(Side::BUY)->id == 2);
    assert(book.level_depth(Side::BUY, 100) == 3);
    book.consume_order(2, 3);
    assert(book.best_order(Side::BUY) == nullptr);
    assert(!book.best_bid());
    book.add_order({101, 3, 4, Side::SELL});
    book.consume_order(3, 1);
    assert(book.level_depth(Side::SELL, 101) == 3);
    assert(book.cancel_order(3));
    assert(book.best_order(Side::SELL) == nullptr);

    // Buy takes the cheapest asks first, preserving arrival order at equal prices.
    MatchingEngine engine;
    assert(!engine.best_bid());
    assert(!engine.best_ask());
    auto trades = engine.add_order({101, 10, 4, Side::SELL});
    assert(trades.empty());
    trades = engine.add_order({100, 11, 3, Side::SELL});
    assert(trades.empty());
    trades = engine.add_order({100, 12, 5, Side::SELL});
    assert(trades.empty());
    trades = engine.add_order({100, 13, 6, Side::BUY});
    assert(trades.size() == 2);
    assert(trades[0].maker_id == 11 && trades[0].taker_id == 13);
    assert(trades[0].price == 100 && trades[0].quantity == 3);
    assert(trades[1].maker_id == 12 && trades[1].quantity == 3);
    assert(trades[1].timestamp > trades[0].timestamp);
    assert(!engine.cancel_order(11));
    assert(!engine.cancel_order(13));
    assert(engine.best_ask() == 100);
    trades = engine.add_order({101, 14, 8, Side::BUY});
    assert(trades.size() == 2);
    assert(trades[0].maker_id == 12 && trades[0].quantity == 2);
    assert(trades[1].maker_id == 10 && trades[1].quantity == 4);
    assert(trades[1].price == 101);
    assert(trades[0].timestamp == 3 && trades[1].timestamp == 4);
    assert(!engine.best_ask());
    assert(engine.best_bid() == 101);

    // Only the unfilled remainder rests; a sell fills it at the resting price.
    trades = engine.add_order({99, 15, 2, Side::SELL});
    assert(trades.size() == 1);
    assert(trades[0].maker_id == 14 && trades[0].taker_id == 15);
    assert(trades[0].price == 101 && trades[0].quantity == 2);
    assert(!engine.best_bid());
    assert(!engine.best_ask());
    assert(!engine.cancel_order(14));

    // Sell takes the highest bids first and stops at its limit.
    MatchingEngine sells;
    sells.add_order({99, 20, 3, Side::BUY});
    sells.add_order({100, 21, 2, Side::BUY});
    sells.add_order({100, 22, 4, Side::BUY});
    trades = sells.add_order({100, 23, 8, Side::SELL});
    assert(trades.size() == 2);
    assert(trades[0].maker_id == 21 && trades[0].quantity == 2);
    assert(trades[1].maker_id == 22 && trades[1].quantity == 4);
    assert(trades[0].price == 100 && trades[1].price == 100);
    assert(sells.best_bid() == 99 && sells.best_ask() == 100);
    assert(sells.cancel_order(23));
    assert(!sells.best_ask());
    trades = sells.add_order({98, 24, 1, Side::SELL});
    assert(trades.size() == 1 && trades[0].quantity == 1);
    assert(trades[0].price == 99);
    trades = sells.add_order({99, 25, 2, Side::SELL});
    assert(trades.size() == 1 && trades[0].quantity == 2);
    assert(!sells.best_bid());
    assert(!sells.best_ask());
}
