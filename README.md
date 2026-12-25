# clob-engine

A C++20 central limit order book and matching engine. It stores buy and sell
limit orders, matches crossing orders by price-time priority, and returns trades
at the resting order's price. Any unfilled quantity remains in the book.

## Design

The order book is a passive data structure: it stores orders and exposes insertion,
cancellation, consumption, best-price, and depth queries. `MatchingEngine` owns the
matching logic, keeping storage and execution rules separate.

- **Price-time priority:** ordered maps keep bids highest-first and asks
  lowest-first; a FIFO list preserves arrival order within each price level.
- **Direct order lookup:** a hash map maps order IDs to list iterators, so
  cancellation can locate an order without scanning the book. Price-level
  lookup still takes O(log P), where P is the number of levels on that side.
- **Simple ownership:** each engine owns one in-memory book. Calls run
  synchronously on one thread, using standard C++ containers.
- **Valid inputs at the boundary:** callers supply valid sides, unused order IDs,
  positive quantities, and totals that fit the quantity type. Consumption requires
  an existing order and cannot exceed its remaining size.

## Specifications

| Property | Implementation |
|---|---|
| Language | C++20 |
| Prices and quantities | Signed 64-bit integers; callers choose the unit scale |
| Order IDs | Unsigned 64-bit integers |
| Matching | Best price first, then FIFO; partial fills supported |
| Trade output | Maker/taker IDs, resting price, quantity, and a monotonic sequence in the `timestamp` field |
| Queries | Best bid/ask, best order on either side, aggregate quantity at a price |
| Storage | In-memory price maps, per-level order lists, and an order-ID hash index |

Best-price and best-order queries are O(1). Insertion, cancellation, consumption,
and depth lookup involve O(log P) price-level access; ID lookup is average O(1).

## Build and run

Requires a C++20 compiler, CMake 3.16+, and a build tool such as Ninja or Visual
Studio. CMake uses an installed Google Benchmark package (1.9.4+) or downloads
v1.9.4 on the first configure; the download requires Git and network access.

From the repository root:

```powershell
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release
ctest --test-dir build-release -C Release --output-on-failure
```

This builds the `clob` library, three correctness test executables, and the
benchmark. Tests cover order-book operations, matching, and 15,000 randomized
operations checked against an independent reference model. Assertions remain
enabled for the tests in Release builds.

Use the library by linking your CMake target to `clob` and including `me.hpp`:

```cpp
#include "me.hpp"

clob::MatchingEngine engine;
engine.add_order({100, 1, 10, clob::Side::SELL});
auto trades = engine.add_order({105, 2, 4, clob::Side::BUY});
// One trade: 4 units at 100. Order 1 remains with 6 units.
```

## Run benchmarks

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
across that batch. The mixed workload counts five API calls per order.

## Recorded performance

Median elapsed time per API call from the [saved benchmark report](benchmarks/report.txt),
recorded December 24, 2026, with 100,000 orders and nine repetitions. The report
was produced by the Windows Release executable and reports eight logical CPUs
at approximately 2.61 GHz. All values below are **nanoseconds per API call**.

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
