#pragma once
#include "clob.hpp"
#include "types.hpp"
#include <vector>


namespace clob {
class MatchingEngine {
private:
    order_book book;
    Timestamp trade_sequence = 0;
public:
    std::vector<Trade> add_order(const Order& order);
    bool cancel_order(OrderId id);
    const Order* best_order(Side side) const;
};
}
