#include "me.hpp"
#include <cassert>
#include <limits>
#include <stdexcept>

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
    book.add_order({101, 3, 4, Side::SELL});
    book.consume_order(3, 1);
    assert(book.level_depth(Side::SELL, 101) == 3);
    assert(book.cancel_order(3));
    assert(book.best_order(Side::SELL) == nullptr);

    // Buy takes the cheapest asks first, preserving arrival order at equal prices.
    MatchingEngine engine;
    assert(engine.best_order(Side::BUY) == nullptr);
    assert(engine.best_order(Side::SELL) == nullptr);
    auto trades = engine.add_order({101, 10, 4, Side::SELL});
    assert(trades.empty());
    trades = engine.add_order({100, 11, 3, Side::SELL});
    assert(trades.empty());
    trades = engine.add_order({100, 12, 5, Side::SELL});
    assert(trades.empty());
    const MatchingEngine& engine_view = engine;
    const Order* first_ask = engine_view.best_order(Side::SELL);
    assert(first_ask && first_ask->id == 11 && first_ask->price == 100 && first_ask->size == 3);
    trades = engine.add_order({100, 13, 6, Side::BUY});
    assert(trades.size() == 2);
    assert(trades[0].maker_id == 11 && trades[0].taker_id == 13);
    assert(trades[0].price == 100 && trades[0].quantity == 3);
    assert(trades[1].maker_id == 12 && trades[1].quantity == 3);
    assert(trades[1].timestamp > trades[0].timestamp);
    assert(!engine.cancel_order(11));
    assert(!engine.cancel_order(13));
    assert(engine.best_order(Side::SELL) && engine.best_order(Side::SELL)->price == 100);
    const Order* remaining_ask = engine_view.best_order(Side::SELL);
    assert(remaining_ask && remaining_ask->id == 12 && remaining_ask->size == 2);
    trades = engine.add_order({101, 14, 8, Side::BUY});
    assert(trades.size() == 2);
    assert(trades[0].maker_id == 12 && trades[0].quantity == 2);
    assert(trades[1].maker_id == 10 && trades[1].quantity == 4);
    assert(trades[1].price == 101);
    assert(trades[0].timestamp == 3 && trades[1].timestamp == 4);
    assert(engine.best_order(Side::SELL) == nullptr);
    assert(engine.best_order(Side::BUY) && engine.best_order(Side::BUY)->price == 101);

    // Only the unfilled remainder rests; a sell fills it at the resting price.
    trades = engine.add_order({99, 15, 2, Side::SELL});
    assert(trades.size() == 1);
    assert(trades[0].maker_id == 14 && trades[0].taker_id == 15);
    assert(trades[0].price == 101 && trades[0].quantity == 2);
    assert(engine.best_order(Side::BUY) == nullptr);
    assert(engine.best_order(Side::SELL) == nullptr);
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
    assert(sells.best_order(Side::BUY) && sells.best_order(Side::BUY)->price == 99 && sells.best_order(Side::SELL) && sells.best_order(Side::SELL)->price == 100);
    assert(sells.cancel_order(23));
    assert(sells.best_order(Side::SELL) == nullptr);
    trades = sells.add_order({98, 24, 1, Side::SELL});
    assert(trades.size() == 1 && trades[0].quantity == 1);
    assert(trades[0].price == 99);
    trades = sells.add_order({99, 25, 2, Side::SELL});
    assert(trades.size() == 1 && trades[0].quantity == 2);
    assert(sells.best_order(Side::BUY) == nullptr);
    assert(sells.best_order(Side::SELL) == nullptr);

    // Rejections happen before matching, without altering orders or trade sequence.
    MatchingEngine guarded;
    guarded.add_order({99, 1, 3, Side::BUY});
    guarded.add_order({101, 2, 5, Side::SELL});
    for (const Order invalid : {
             Order{101, 3, 0, Side::BUY},
             Order{99, 3, -1, Side::SELL},
             Order{101, 3, 2, static_cast<Side>(42)},
             Order{101, 1, 2, Side::BUY},
             Order{99, 2, 2, Side::SELL},
             Order{98, 1, 2, Side::BUY}}) {
        bool rejected = false;
        try {
            guarded.add_order(invalid);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
        assert(guarded.best_order(Side::BUY) && guarded.best_order(Side::BUY)->price == 99);
        assert(guarded.best_order(Side::SELL) && guarded.best_order(Side::SELL)->price == 101);
        assert(!guarded.cancel_order(3));
    }
    trades = guarded.add_order({101, 3, 5, Side::BUY});
    assert(trades.size() == 1);
    assert(trades[0].maker_id == 2 && trades[0].quantity == 5);
    assert(trades[0].timestamp == 1);
    trades = guarded.add_order({99, 4, 3, Side::SELL});
    assert(trades.size() == 1);
    assert(trades[0].maker_id == 1 && trades[0].quantity == 3);
    assert(trades[0].timestamp == 2);
    assert(guarded.best_order(Side::BUY) == nullptr && guarded.best_order(Side::SELL) == nullptr);
    // IDs become available again after full fills or cancellation.
    guarded.add_order({102, 2, 1, Side::SELL});
    assert(guarded.cancel_order(2));
    guarded.add_order({102, 2, 1, Side::SELL});
    assert(guarded.cancel_order(2));

    for (Side side : {Side::BUY, Side::SELL}) {
        MatchingEngine bounded;
        const auto limit = std::numeric_limits<Quantity>::max();
        const auto opposite = side == Side::BUY ? Side::SELL : Side::BUY;
        bounded.add_order({100, 1, limit, side});
        bool rejected = false;
        try {
            bounded.add_order({100, 2, 1, side});
        } catch (const std::overflow_error&) {
            rejected = true;
        }
        assert(rejected);
        assert(!bounded.cancel_order(2));
        trades = bounded.add_order({100, 3, 1, opposite});
        assert(trades.size() == 1 && trades[0].quantity == 1);
        assert(trades[0].maker_id == 1 && trades[0].timestamp == 1);
        bounded.add_order({100, 2, 1, side});
        trades = bounded.add_order({100, 4, limit, opposite});
        assert(trades.size() == 2);
        assert(trades[0].maker_id == 1 && trades[0].quantity == limit - 1);
        assert(trades[1].maker_id == 2 && trades[1].quantity == 1);
        assert(trades[0].timestamp == 2 && trades[1].timestamp == 3);
        assert(bounded.best_order(Side::BUY) == nullptr && bounded.best_order(Side::SELL) == nullptr);
    }

    // The engine defines no market-specific price floor or reserved order ID.
    MatchingEngine signed_prices;
    signed_prices.add_order({std::numeric_limits<Price>::min(), 0, 1, Side::SELL});
    trades = signed_prices.add_order({std::numeric_limits<Price>::max(), 1, 1, Side::BUY});
    assert(trades.size() == 1 && trades[0].price == std::numeric_limits<Price>::min());
}
