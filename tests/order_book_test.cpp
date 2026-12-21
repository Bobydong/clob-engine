#include "clob.hpp"

#include <cassert>
#include <limits>
#include <type_traits>

int main() {
    using namespace clob;
    static_assert(!std::is_copy_constructible_v<order_book>);
    static_assert(!std::is_copy_assignable_v<order_book>);

    order_book book;
    const order_book& view = book;
    assert(!view.best_bid());
    assert(!view.best_ask());
    assert(view.level_depth(Side::BUY, 100) == 0);
    assert(!book.cancel_order(99));

    book.add_order({100, 1, 5, Side::BUY});
    book.add_order({100, 2, 7, Side::BUY});
    book.add_order({99, 3, 3, Side::BUY});
    book.add_order({100, 4, 4, Side::SELL});
    book.add_order({101, 5, 6, Side::SELL});
    assert(view.best_bid() == 100);
    assert(view.best_ask() == 100);
    assert(view.level_depth(Side::BUY, 100) == 12);
    assert(view.level_depth(Side::SELL, 100) == 4);

    assert(book.cancel_order(1));
    assert(view.level_depth(Side::BUY, 100) == 7);
    assert(!book.cancel_order(1));
    assert(book.cancel_order(2));
    assert(view.level_depth(Side::BUY, 100) == 0);
    assert(view.best_bid() == 99);
    assert(book.cancel_order(4));
    assert(view.level_depth(Side::SELL, 100) == 0);
    assert(view.best_ask() == 101);
    assert(book.cancel_order(3));
    assert(book.cancel_order(5));
    assert(!view.best_bid());
    assert(!view.best_ask());

    // An erased ID can be used again, including at a removed price level.
    book.add_order({100, 1, 2, Side::SELL});
    assert(book.cancel_order(1));

    const auto maximum = std::numeric_limits<Quantity>::max();
    book.add_order({100, 7, maximum, Side::BUY});
    assert(view.level_depth(Side::BUY, 100) == maximum);
    assert(book.cancel_order(7));
    assert(!view.best_bid());
}
