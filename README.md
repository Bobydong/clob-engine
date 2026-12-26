# clob-engine

A C++20 limit order book and matching engine. It stores buy and sell
limit orders, matches crossing orders by price-time priority, and returns trades executed. Any unfilled quantity rests in the book.

## Build and run

Build the 'clob' library, tests, and benchmarks from the root:

```powershell
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release
```

Fun the tests:
```powershell
ctest --test-dir build-release -C Release --output-on-failure
```

Tests cover order-book operations, matching, and 15,000 randomized operations checked against an independent reference model. Assertions remain enabled for the tests in Release builds. Regression tests also cover rejected requests, overflow, book insertion rollback under allocation failures, and latency percentile calculations.

Use the library by linking your CMake target to `clob` and including `me.hpp`:

```cpp
#include "me.hpp"

clob::MatchingEngine engine;
engine.add_order({100, 1, 10, clob::Side::SELL});
auto trades = engine.add_order({105, 2, 4, clob::Side::BUY});
// One trade: 4 units at 100. Order 1 remains with 6 units.
```


## Design

The order book is a passive data structure: it stores orders and exposes managing functions. The matching engine owns the
matching logic, keeping storage and execution rules separate.

- **Price-time priority:** 
    - `map` gives O(1) access to highest bid and lowest ask price levels.
    - Price levels are doubly-linked `list`, managed under FIFO. 
- **Direct order lookup:** 
    - `unordered_map` map order IDs to `list iterators`, to identify the order in O(1). 
    - Canceling the order is O(log(P)), where P is the number of levels on that side.
- **Validation at entry:** 
    - The engine rejects invalid sides, negative sizes, and duplicate active IDs before matching. 
    - Book insertion also rejects duplicate IDs, checks price-level quantity overflow, and rolls back failed allocations. Trusted book operations use Debug assertions for their preconditions.

## Matching flow

When `MatchingEngine::add_order` receives an order:

1. Validate its side, positive size, and active-ID uniqueness before matching.
2. Call `book.best_order(opposite_side)` to read the oldest order at the best opposing price: the lowest ask for an incoming buy, or the highest bid for an incoming sell. Stop if that side is empty.
3. Check the incoming limit price. A buy can match an ask at or below its limit; a sell can match a bid at or above its limit. Stop if the price does not cross.
4. Record a trade at the resting order's price for the smaller of the incoming and resting quantities.
5. Call `book.consume_order(resting_id, quantity)` to update the resting order and its price-level depth. A partial fill preserves FIFO position; a full fill removes the order and removes its price level if empty. Reduce the incoming quantity by the same amount.
6. Repeat from step 2 while incoming quantity remains. If any quantity is left
   when matching stops, insert that remainder with `book.add_order`. Return the collected trades.

`best_order` only reads the book; `consume_order` changes it. The matching engine decides whether and how much to execute.

## Implementation deep dive

### Ownership and query results

The order-ID index stores iterators into the book's FIFO lists. Copying the book would copy iterators that still refer to the original lists, so `order_book` disables copy construction and copy assignment. Create separate instances for independent books.

`best_order(side)` is available on both `order_book` and `MatchingEngine`. It returns a read-only pointer to the oldest order at that side's best price, or `nullptr` if the side is empty. Read its `price`, `id`, and `size` for the quote and the next resting order to execute. The pointer becomes invalid when that order is removed or the book is destroyed. A partial fill updates the pointed-to order while preserving its FIFO position.

### Order-book function contracts

Direct callers must supply a valid `Side` to `best_order`, `level_depth`, and `add_order`. Insertion also requires a positive size. `consume_order` requires an existing ID and `0 < quantity <= remaining size`. These preconditions are asserted in Debug builds and unchecked in Release builds.

| Method | Behavior |
|---|---|
| `best_order(side)` | Read the next resting order and its price; return `nullptr` if that side is empty |
| `level_depth(side, price)` | Return aggregate remaining quantity at the level, or zero if missing |
| `contains(id)` | Report whether an order ID is currently resting in the book |
| `add_order(order)` | Append an order at its price level and update the ID index and depth |
| `consume_order(id, quantity)` | Reduce size and depth; remove fully consumed orders and empty levels |
| `cancel_order(id)` | Remove an order and update depth; return `false` if the ID is missing |

Book insertion throws `std::invalid_argument` for duplicate active IDs and `std::overflow_error` when the price-level total would exceed `Quantity`'s maximum. These checks remain active in Release. A failed insertion leaves the book unchanged, including when allocation fails. IDs become reusable after cancellation or full consumption.