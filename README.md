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
    - `ordered_map` gives O(1) access to highest bid and lowest ask price levels.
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
2. Call `book.best_order(opposite_side)` to read the oldest order at the best
   opposing price: the lowest ask for an incoming buy, or the highest bid for
   an incoming sell. Stop if that side is empty.
3. Check the incoming limit price. A buy can match an ask at or below its limit;
   a sell can match a bid at or above its limit. Stop if the price does not cross.
4. Record a trade at the resting order's price for the smaller of the incoming
   and resting quantities.
5. Call `book.consume_order(resting_id, quantity)` to update the resting order
   and its price-level depth. A partial fill preserves FIFO position; a full
   fill removes the order and removes its price level if empty. Reduce the
   incoming quantity by the same amount.
6. Repeat from step 2 while incoming quantity remains. If any quantity is left
   when matching stops, insert that remainder with `book.add_order`. Return the
   collected trades.

`best_order` only reads the book; `consume_order` changes it. The matching
engine decides whether and how much to execute.

## Specifications

| Property | Implementation |
|---|---|
| Language | C++20 |
| Prices and quantities | Signed 64-bit integers; callers choose the unit scale |
| Order IDs | Unsigned 64-bit integers |
| Matching | Best price first, then FIFO; partial fills supported |
| Book operations | Add orders, cancel by ID, and consume part or all of an order |
| Trade output | Maker/taker IDs, resting price, quantity, and a monotonic sequence in the `timestamp` field |
| Queries | Best bid/ask, best order on either side, aggregate quantity at a price |
| Storage | In-memory price maps, per-level order lists, and an order-ID hash index |

Best-order queries are O(1); read the returned order's `price` for the best price.
Insertion, cancellation, consumption,
and depth lookup involve O(log P) price-level access; ID lookup is average O(1).

## Implementation deep dive

### Ownership and query results

The order-ID index stores iterators into the book's FIFO lists. Copying the book
would copy iterators that still refer to the original lists, so `order_book`
disables copy construction and copy assignment. Create separate instances for
independent books.

`best_order(side)` is available on both `order_book` and `MatchingEngine`. It
returns a read-only pointer to the oldest order at that side's best price, or
`nullptr` if the side is empty. Read its `price`, `id`, and `size` for the quote
and the next resting order to execute. The pointer becomes invalid
when that order is removed or the book is destroyed. A partial fill updates the
pointed-to order while preserving its FIFO position.

### Order-book API contracts

Direct callers must supply a valid `Side` to `best_order`, `level_depth`, and
`add_order`. Insertion also requires a positive size. `consume_order` requires
an existing ID and `0 < quantity <= remaining size`. These preconditions are
asserted in Debug builds and unchecked in Release builds.

| Method | Behavior |
|---|---|
| `best_order(side)` | Read the next resting order and its price; return `nullptr` if that side is empty |
| `level_depth(side, price)` | Return aggregate remaining quantity at the level, or zero if missing |
| `contains(id)` | Report whether an order ID is currently resting in the book |
| `add_order(order)` | Append an order at its price level and update the ID index and depth |
| `consume_order(id, quantity)` | Reduce size and depth; remove fully consumed orders and empty levels |
| `cancel_order(id)` | Remove an order and update depth; return `false` if the ID is missing |

Book insertion throws `std::invalid_argument` for duplicate active IDs and
`std::overflow_error` when the price-level total would exceed `Quantity`'s
maximum. These checks remain active in Release. A failed insertion leaves the
book unchanged, including when allocation fails. IDs become reusable after
cancellation or full consumption.

### Matching-engine validation and failures

`MatchingEngine::add_order` rejects invalid sides, nonpositive sizes, and duplicate
active IDs with `std::invalid_argument` before matching begins. It propagates
`std::overflow_error` if insertion of the resting remainder would overflow a
price level. These rejections leave the engine unchanged.

All representable signed 64-bit prices are allowed; the application defines
price units and any market-specific price/tick rules.

Allocation failure during multi-fill matching can leave earlier fills applied.
Callers must not retry as though the request was rejected without execution.
This differs from book insertion, which rolls back on allocation failure.

### Trade sequencing

`Timestamp` is an unsigned 64-bit alias; the type itself does not enforce a
clock or unit. The matching engine uses `Trade::timestamp` as a monotonically
increasing per-engine trade counter starting at one, rather than nanoseconds
since the epoch.



## Benchmarks

### Throughput

```powershell
.\build-release\order_book_benchmark.exe
```

The defaults are **100,000 orders per batch**, **nine repetitions**, and **20
cases**: ten workloads with price ranges of 16 and 1,024 per side. To change the
order count and repetitions, or run a subset:

```powershell
.\build-release\order_book_benchmark.exe 500000 5
.\build-release\order_book_benchmark.exe 100000 9 --benchmark_filter="depth"
```

With a Visual Studio generator, use
`.\build-release\Release\order_book_benchmark.exe` instead. On Linux or macOS,
use `./build-release/order_book_benchmark`. Disable benchmarks at configure time
with `-DBUILD_BENCHMARKS=OFF` if you only need the library and tests.

Results appear in the terminal and are saved automatically to
`benchmarks/order_book_report_<timestamp>.json`. To write a readable text report:

```powershell
.\build-release\order_book_benchmark.exe 100000 9 --benchmark_out=benchmarks/report.txt --benchmark_out_format=console
```

Google Benchmark warms up each case and adjusts the measured batch count.
Each batch uses a fresh book and a fixed input seed; input generation, setup,
and destruction are excluded from timing. `Time` and `CPU` describe a whole
batch; `time/op` and `items_per_second` describe individual API calls averaged
across that batch. The mixed workload counts five API calls per order. The best-price workload
reads `best_order(side)->price`; the best-order workload reads its ID.

### Individual-operation latency

```powershell
.\build-release\order_latency_benchmark.exe
```

This separate suite reports **p50, p95, p99, and maximum latency** in nanoseconds
across individual API calls or incoming matching requests. The defaults are
100,000 measured samples per case, 1,000 discarded warmup samples on a separate
fixture, and 10,000 initial background orders. It runs **27 cases**: a timing
baseline plus nine book workloads and four engine workloads, each with 16- and
1,024-price ranges.

The book cases measure growing insertion, insertion at existing/new levels,
cancellation, partial/full consumption, best-order queries, and depth hits/misses.
The engine cases measure orders that rest, cancellation, a one-fill request,
and a many-fill request (32 fills by default). Fill cases alternate incoming
buys and sells and execute at the resting prices in price-time order. One
many-fill sample times the **whole incoming request**, including all its fills.

```powershell
.\build-release\order_latency_benchmark.exe --samples=200000 --book-size=50000
.\build-release\order_latency_benchmark.exe --filter=engine/many-fills --fills=64
.\build-release\order_latency_benchmark.exe --out=benchmarks/my-latency-run
.\build-release\order_latency_benchmark.exe --list
```

The suite displays results as each case finishes and automatically writes both
`benchmarks/order_latency_report_<timestamp>.txt` and `.json`. `--out` overrides
the filename prefix; `--filter` selects names by substring and always includes
the timing baseline. Use `--help` for all options. Visual Studio builds put this
executable under `build-release\Release` as well.

Samples use `std::chrono::steady_clock` with Google Benchmark optimization
barriers. The latency suite collects its own samples; Google Benchmark's
batch statistics are not used as operation percentiles. Samples are preallocated
and recorded after the end timestamp. Percentiles use nearest rank: sort the
samples and select rank `ceil(percentile * sample_count)`, without interpolation.

Setup, fixture restoration, result validation, sorting, and report writing are
excluded. Matching latency includes entry validation, matching, and creation of
the returned trade vector; caller destruction of that vector is excluded. Except
for growing insertion (which starts empty), cases restore book occupancy between
samples. Restoration and validation warm caches and allocators, so these measure
service time with warm fixtures.

The `timing/baseline` row measures an empty call through the same timing harness.
Its overhead is **included in the raw measurements and never subtracted**; short
queries may be dominated by timer resolution and overhead. Keep the throughput
suite for those comparisons. Use many samples and repeat runs on an idle Release
build when evaluating the tail. These measurements exclude queueing and network
delays and do not establish end-to-end p99 under offered load.

## Recorded performance

Median elapsed time per API call from the [saved benchmark report](benchmarks/report.txt),
recorded December 24, 2026, with 100,000 orders and nine repetitions. The report
was produced by the Windows Release executable and reports eight logical CPUs
at approximately 2.61 GHz. This run predates the validation, insertion rollback, and query API
changes; rerun benchmarks to measure the current implementation. All values below
are **nanoseconds per API call**.

| Workload | 16-price range | 1,024-price range |
|---|---:|---:|
| Insert into a growing book | 206.3 | 288.6 |
| Insert at unique prices | 339.5 | 312.2 |
| Cancel by ID | 1,328.9 | 1,249.6 |
| Partial consumption | 313.3 | 646.3 |
| Full consumption | 982.6 | 1,223.1 |
| Best price lookup | 34.6 | 30.2 |
| Best order lookup | 19.0 | 34.8 |
| Depth lookup: existing level | 57.1 | 118.4 |
| Depth lookup: missing level | 33.4 | 40.2 |
| Mixed workload | 227.1 | 274.2 |

For the 16-price range, the recorded median throughput was **4.85 million
insertions/s** into a growing book and **52.54 million best-order lookups/s**.
Unique-price insertion creates a new price level for every order, regardless
of the price-range label. Cancellation and full consumption drain the book;
the mixed workload maintains a constant order count.

These measurements cover the order-book API on one machine. They are batch
averages rather than individual-order latency percentiles, and exclude the
matching engine. Compare changes using repeated Release runs on an otherwise
idle machine.
