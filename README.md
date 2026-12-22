# clob-engine

Build and run correctness tests (C++20):

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Tests cover book operations, matching, and 15,000 deterministic randomized
operations checked against an independent vector model. The model checks depth,
best prices, FIFO ordering, partial/full consumption, cancellation, and draining
the book. Assertions remain enabled for test targets in Release builds too.

For benchmarks, use a separate optimized build directory:

```powershell
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release
ctest --test-dir build-release -C Release --output-on-failure
.\build-release\order_book_benchmark.exe
```

With a Visual Studio generator, the executable is in
`.\build-release\Release\order_book_benchmark.exe` instead.
Ninja uses `CMAKE_BUILD_TYPE`; `--config` selects the configuration for generators
such as Visual Studio.

Optional arguments select the number of orders and measured samples:

```powershell
.\build-release\order_book_benchmark.exe 500000 15
```

Each run also saves the results to `benchmarks/order_book_report_<timestamp>.txt`
and prints the report path. The report includes the UTC start time, build mode,
order/sample counts, workload results, and checksum. The filename timestamp is
Unix time in milliseconds. CMake builds always write to the source repository's
`benchmarks` folder, regardless of the directory from which you run the executable.
Direct compiler builds default to `benchmarks` under the current working directory;
that directory must already exist. Generated reports are ignored by Git.

The benchmark uses a fixed seed and runs each workload with 16 and 1,024 possible
prices per side. It measures growing-book insertion, insertion at unique price
levels, shuffled cancellation, partial/full consumption, best-price and best-order
queries, depth hits/misses, and a mix that maintains a constant order count.
Each mixed iteration counts five API calls. Other rows count one call per order.
Growing-book results include allocation and hash-map growth; cancellation and
full consumption drain the book, so their occupancy changes during a batch.

Reports show median ns/operation, p95 of batch-average ns/operation, and millions
of operations/second derived from the median. Setup, random-data generation,
and destruction are excluded. Timing includes loop, input access, and checksum
overhead. Each workload gets one warmup and a fresh book per sample. Query results
feed a printed checksum to keep the work observable. These are single-threaded
microbenchmarks of the book, not matching-engine or end-to-end latency figures.
Use repeated runs on an otherwise idle machine when comparing changes. With
fewer than 20 samples, the reported p95 is the slowest batch.

Benchmarks run manually, outside CTest, with no machine-dependent pass/fail
threshold. Disable their build with `-DBUILD_BENCHMARKS=OFF` if desired.
