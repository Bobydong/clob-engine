#include "clob.hpp"

#include <cassert>
#include <limits>
#include <stdexcept>
#include <type_traits>

int main() {
    using namespace clob;
    static_assert(!std::is_copy_constructible_v<order_book>);
    static_assert(!std::is_copy_assignable_v<order_book>);

    order_book book;
    const order_book& view = book;
    assert(view.best_order(Side::BUY) == nullptr);
    assert(view.best_order(Side::SELL) == nullptr);
    assert(view.level_depth(Side::BUY, 100) == 0);
    assert(!book.cancel_order(99));

    book.add_order({100, 1, 5, Side::BUY});
    book.add_order({100, 2, 7, Side::BUY});
    book.add_order({99, 3, 3, Side::BUY});
    book.add_order({100, 4, 4, Side::SELL});
    book.add_order({101, 5, 6, Side::SELL});
    assert(view.best_order(Side::BUY) && view.best_order(Side::BUY)->price == 100);
    assert(view.best_order(Side::SELL) && view.best_order(Side::SELL)->price == 100);
    assert(view.level_depth(Side::BUY, 100) == 12);
    assert(view.level_depth(Side::SELL, 100) == 4);

    assert(book.cancel_order(1));
    assert(view.level_depth(Side::BUY, 100) == 7);
    assert(!book.cancel_order(1));
    assert(book.cancel_order(2));
    assert(view.level_depth(Side::BUY, 100) == 0);
    assert(view.best_order(Side::BUY) && view.best_order(Side::BUY)->price == 99);
    assert(book.cancel_order(4));
    assert(view.level_depth(Side::SELL, 100) == 0);
    assert(view.best_order(Side::SELL) && view.best_order(Side::SELL)->price == 101);
    assert(book.cancel_order(3));
    assert(book.cancel_order(5));
    assert(view.best_order(Side::BUY) == nullptr);
    assert(view.best_order(Side::SELL) == nullptr);

    // An erased ID can be used again, including at a removed price level.
    book.add_order({100, 1, 2, Side::SELL});
    assert(book.cancel_order(1));

    const auto maximum = std::numeric_limits<Quantity>::max();
    book.add_order({100, 7, maximum, Side::BUY});
    assert(view.level_depth(Side::BUY, 100) == maximum);
    assert(book.cancel_order(7));
    assert(view.best_order(Side::BUY) == nullptr);

    // Reject duplicate IDs before touching any level, on either side.
    for (Side side : {Side::BUY, Side::SELL}) {
        order_book guarded;
        assert(!guarded.contains(1));
        guarded.add_order({100, 1, 5, side});
        assert(guarded.contains(1));
        for (Side duplicate_side : {Side::BUY, Side::SELL}) {
            for (Price price : {100, 101}) {
                bool rejected = false;
                try {
                    guarded.add_order({price, 1, 3, duplicate_side});
                } catch (const std::invalid_argument&) {
                    rejected = true;
                }
                assert(rejected);
                assert(guarded.level_depth(side, 100) == 5);
                assert(guarded.level_depth(side, 101) == 0);
                assert(guarded.best_order(side)->id == 1);
                assert(guarded.best_order(side)->size == 5);
                const auto other = side == Side::BUY ? Side::SELL : Side::BUY;
                assert(guarded.best_order(other) == nullptr);
            }
        }
        assert(guarded.cancel_order(1));
        assert(!guarded.contains(1));
    }

    // Overflow leaves the old depth intact and the rejected ID reusable.
    for (Side side : {Side::BUY, Side::SELL}) {
        order_book guarded;
        const auto limit = std::numeric_limits<Quantity>::max();
        guarded.add_order({100, 1, limit, side});
        bool rejected = false;
        try {
            guarded.add_order({100, 2, 1, side});
        } catch (const std::overflow_error&) {
            rejected = true;
        }
        assert(rejected);
        assert(guarded.level_depth(side, 100) == limit);
        assert(!guarded.contains(2));
        assert(!guarded.cancel_order(2));
        guarded.consume_order(1, 1);
        guarded.add_order({100, 2, 1, side});
        assert(guarded.level_depth(side, 100) == limit);
        assert(guarded.cancel_order(1));
        assert(guarded.level_depth(side, 100) == 1);
        assert(guarded.best_order(side)->id == 2);
    }
}
