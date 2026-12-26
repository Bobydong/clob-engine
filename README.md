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

## Individual-operation latency benchmarks

The suite measures book insertion, cancellation, consumption, and queries, plus
matching-engine requests that rest, cancel, or execute one or many fills. It
reports p50, p95, p99, p99.9, p99.99, and maximum latency across 27 cases.

Run from the project root after building Release:

```powershell
.\build-release\order_latency_benchmark.exe --samples=10000000 --warmup=10000 --out=benchmarks/latency-run
```

Results print to the terminal and save to `benchmarks/latency-run.txt`.
Add `--filter=engine/` to run only engine cases and the timing baseline.

### Recorded results

[Full report](benchmarks/latency-run.txt), December 26, 2026: Windows Release,
eight logical CPUs, 10 million samples per case, 10,000 discarded warmups,
and 10,000 background orders. Values below are **microseconds**; ranges span
the 16- and 1,024-price configurations. Matching times cover the whole request.

| Operation | p99 | p99.9 | p99.99 |
|---|---:|---:|---:|
| Book: growing insertion | 0.2-0.4 | 12.7-15.9 | 60.3-60.9 |
| Book: insert at existing level | 0.2-0.3 | 0.4-0.8 | 2.9-9.5 |
| Book: insert at new level | 0.2-0.3 | 0.5 | 4.3-6.2 |
| Book: cancel | 0.3-0.5 | 0.9-1.6 | 13.6-15.6 |
| Book: partial consumption | 0.2-0.4 | 0.6-0.9 | 7.8-10.3 |
| Book: full consumption | 0.2 | 0.4-0.6 | 4.0-5.0 |
| Book: best-order query | 0.1 | 0.1 | 0.4 |
| Book: depth hit | 0.1 | 0.1-0.2 | 0.6-1.2 |
| Book: depth miss | 0.1 | 0.1 | 0.4-0.6 |
| Engine: rest unmatched order | 0.2-0.3 | 0.3-0.6 | 2.5-4.1 |
| Engine: cancel | 0.3 | 0.7 | 5.6-8.0 |
| Engine: one fill | 0.2-0.3 | 0.4-0.5 | 3.0-3.2 |
| Engine: 32 fills | 3.8-4.5 | 7.3-8.2 | 31.1-35.3 |

Measurements use nearest-rank percentiles with warm fixtures, including timer and optimization-barrier overhead. Setup, restoration, validation, and caller destruction of returned trades are excluded, as are network and queueing delays. The growing-insertion case starts empty and reaches 10 million orders; its maximum was about 98 ms in this run.

This machine's timer advances in 100 ns steps. A 0 ns sample means both timestamps fell within one tick; best-order queries match the timing baseline through p99.99. 


