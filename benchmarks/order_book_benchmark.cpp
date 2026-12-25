#include "clob.hpp"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace clob;

#ifndef CLOB_BENCHMARK_REPORT_DIR
#define CLOB_BENCHMARK_REPORT_DIR "benchmarks"
#endif

// Google Benchmark times batches; each iteration uses an independent book.
template<class Setup, class Work>
void measure(benchmark::State& state, std::string_view selected, std::string_view name,
             std::size_t operations, Setup setup, Work work) {
    if (selected != name) {
        return;
    }
    for (auto _ : state) {
        state.PauseTiming();
        {
            order_book book;
            setup(book);
            state.ResumeTiming();
            auto result = work(book);
            benchmark::DoNotOptimize(result);
            benchmark::ClobberMemory();
            state.PauseTiming();
        } // Destruction is excluded, just like fixture construction and setup.
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(operations));
    // Invert operations/second; the console formats seconds with SI prefixes.
    state.counters["time/op"] = benchmark::Counter(
        static_cast<double>(operations),
        benchmark::Counter::kIsIterationInvariantRate | benchmark::Counter::kInvert);
}

void run_workload(benchmark::State& state, std::string_view selected,
                  std::size_t count, std::size_t levels) {
    std::vector<Order> orders;
    std::vector<std::size_t> indices(count);
    std::mt19937 random(42);
    std::iota(indices.begin(), indices.end(), 0);
    std::shuffle(indices.begin(), indices.end(), random);
    for (std::size_t i = 0; i < count; ++i) {
        orders.push_back({1000 + static_cast<Price>(random() % levels), i + 1, 10,
                          random() % 2 == 0 ? Side::BUY : Side::SELL});
    }
    auto empty = [](order_book&) {};
    auto populate = [&](order_book& book) {
        for (const auto& order : orders) {
            book.add_order(order);
        }
    };

    measure(state, selected, "add / growing book", count, empty, [&](order_book& book) {
        for (const auto& order : orders) {
            book.add_order(order);
        }
        const auto* bid = book.best_order(Side::BUY);
        const auto* ask = book.best_order(Side::SELL);
        return (bid ? bid->price : 0) + (ask ? ask->price : 0);
    });
    measure(state, selected, "add / new price levels", count, empty, [&](order_book& book) {
        for (std::size_t i = 0; i < count; ++i) {
            book.add_order({static_cast<Price>(i), i + 1, 10, Side::BUY});
        }
        const auto* bid = book.best_order(Side::BUY);
        return bid ? bid->price : 0;
    });
    measure(state, selected, "cancel / shuffled IDs", count, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.cancel_order(orders[i].id);
        }
        return result;
    });
    measure(state, selected, "consume / partial", count, populate, [&](order_book& book) {
        for (auto i : indices) {
            book.consume_order(orders[i].id, 1);
        }
        return book.best_order(orders.front().side)->size;
    });
    measure(state, selected, "consume / full", count, populate, [&](order_book& book) {
        for (auto i : indices) {
            book.consume_order(orders[i].id, 10);
        }
        return (book.best_order(Side::BUY) != nullptr)
            + (book.best_order(Side::SELL) != nullptr);
    });
    measure(state, selected, "best price", count, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            const auto* order = book.best_order(orders[i].side);
            result += order ? order->price : 0;
        }
        return result;
    });
    measure(state, selected, "best order", count, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            auto order = book.best_order(orders[i].side);
            result += order ? order->id : 0;
        }
        return result;
    });
    measure(state, selected, "depth / hit", count, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.level_depth(orders[i].side, orders[i].price);
        }
        return result;
    });
    measure(state, selected, "depth / miss", count, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.level_depth(orders[i].side, orders[i].price + levels);
        }
        return result;
    });
    measure(state, selected, "mixed / steady size", count * 5, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            const auto& order = orders[i];
            result += book.cancel_order(order.id);
            OrderId replacement = count + order.id;
            book.add_order({order.price, replacement, 10, order.side});
            book.consume_order(replacement, 1);
            result += book.level_depth(order.side, order.price);
            result += book.best_order(order.side)->id;
        }
        return result;
    });
}

bool parse_positive(std::string_view text, std::size_t& value) {
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && value > 0;
}

int main(int argc, char** argv) {
    std::size_t count = 100000;
    std::size_t repeats = 9;
    int first_flag = 1;
    if (first_flag < argc && !std::string_view(argv[first_flag]).starts_with("--")) {
        if (!parse_positive(argv[first_flag++], count) || count > 10000000) {
            std::cerr << "Orders must be between 1 and 10000000.\n";
            return 1;
        }
    }
    if (first_flag < argc && !std::string_view(argv[first_flag]).starts_with("--")) {
        if (!parse_positive(argv[first_flag++], repeats) || repeats > 1000) {
            std::cerr << "Samples must be between 1 and 1000.\n";
            return 1;
        }
    }

    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto report_path = std::filesystem::path(CLOB_BENCHMARK_REPORT_DIR)
        / ("order_book_report_" + std::to_string(milliseconds) + ".json");
    // Defaults precede user flags so explicit Google Benchmark flags take priority.
    std::vector<std::string> arguments{
        argv[0], "--benchmark_repetitions=" + std::to_string(repeats),
        "--benchmark_min_warmup_time=0.05",
        "--benchmark_out=" + report_path.string(), "--benchmark_out_format=json"};
    for (int i = first_flag; i < argc; ++i) {
        arguments.emplace_back(argv[i]);
    }
    std::vector<char*> benchmark_argv;
    for (auto& argument : arguments) {
        benchmark_argv.push_back(argument.data());
    }
    int benchmark_argc = static_cast<int>(benchmark_argv.size());
    benchmark_argv.push_back(nullptr);
    benchmark::Initialize(&benchmark_argc, benchmark_argv.data());
    if (benchmark::ReportUnrecognizedArguments(benchmark_argc, benchmark_argv.data())) {
        return 1;
    }

    constexpr std::string_view workloads[]{
        "add / growing book", "add / new price levels", "cancel / shuffled IDs",
        "consume / partial", "consume / full", "best price", "best order",
        "depth / hit", "depth / miss", "mixed / steady size"};
    for (auto workload : workloads) {
        for (std::size_t levels : {16u, 1024u}) {
            const auto name = std::string(workload) + "/" + std::to_string(count)
                + "/" + std::to_string(levels);
            benchmark::RegisterBenchmark(name.c_str(),
                [workload, count, levels](benchmark::State& state) {
                    run_workload(state, workload, count, levels);
                })->UseRealTime()->Unit(benchmark::kNanosecond);
        }
    }
    benchmark::AddCustomContext("workload", "fixed seed 42; fresh book per batch; setup/destruction excluded");
    benchmark::AddCustomContext("timing", "Time/CPU are per batch; time/op and items_per_second are per API call");
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
}
