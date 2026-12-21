#pragma once
#include <cstdint>
#include <list>

namespace clob{

using Price = std::int64_t; 
using OrderId = std::uint64_t;
using Quantity = std::int64_t;
using Timestamp = std::uint64_t;  // monotonic counter or nanoseconds since epoch

enum class Side {BUY, SELL};

struct Order{
    Price price;
    OrderId id;
    Quantity size;
    Side side;
};
using OrderLocation = std::list<Order>::iterator;

struct PriceLevel {
    std::list<Order> orders;
    Quantity total_quantity = 0;
};

struct Trade{
    OrderId maker_id;
    OrderId taker_id;
    Price price;
    Quantity quantity; 
    Timestamp timestamp;
};

}