#include "latency_statistics.hpp"
#include "me.hpp"

#include <benchmark/benchmark.h>

#include <charconv>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

#ifndef CLOB_BENCHMARK_REPORT_DIR
#define CLOB_BENCHMARK_REPORT_DIR "benchmarks"
#endif

namespace {

using namespace clob;
using Clock = std::chrono::steady_clock;

struct Config {
    std::size_t samples = 100000;
    std::size_t book_size = 10000;
    std::size_t fills = 32;
    std::size_t warmup = 1000;
    std::string filter;
    std::filesystem::path output;
    bool list = false;
};

struct Result {
    std::string name;
    std::size_t price_range;
    std::size_t initial_orders;
    std::size_t trades_per_sample;
    latency::Summary latency;
};

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::logic_error(message);
    }
}

// Keep returned objects alive until after the end timestamp. In particular,
// a matching request includes trade-vector creation, but not caller destruction.
template<class Work, class Check>
void record(std::vector<double>* samples, std::size_t index, Work work, Check check) {
    benchmark::ClobberMemory();
    const auto start = Clock::now();
    if constexpr (std::is_void_v<std::invoke_result_t<Work>>) {
        work();
        benchmark::ClobberMemory();
        const auto finish = Clock::now();
        check();
        if (samples) {
            (*samples)[index] = std::chrono::duration<double, std::nano>(finish - start).count();
        }
    } else {
        auto result = work();
        benchmark::DoNotOptimize(result);
        benchmark::ClobberMemory();
        const auto finish = Clock::now();
        check(result);
        if (samples) {
            (*samples)[index] = std::chrono::duration<double, std::nano>(finish - start).count();
        }
    }
}

std::vector<Order> make_orders(std::size_t count, std::size_t levels, bool engine) {
    std::mt19937 random(42);
    std::vector<Order> orders;
    orders.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Side side = i % 2 == 0 ? Side::BUY : Side::SELL;
        const Price offset = engine && side == Side::SELL ? 4 * levels : 0;
        orders.push_back({1000 + static_cast<Price>(random() % levels) + offset,
                          i + 1, 10, side});
    }
    return orders;
}

std::vector<std::size_t> shuffled_indices(std::size_t count) {
    std::vector<std::size_t> indices(count);
    std::iota(indices.begin(), indices.end(), 0);
    std::mt19937 random(42);
    std::shuffle(indices.begin(), indices.end(), random);
    return indices;
}

enum class BookCase { Growing, Existing, NewLevel, Cancel, Partial, Full, Best, Hit, Miss };

void run_book(const Config& config, BookCase workload, std::size_t levels,
              std::size_t count, std::vector<double>* samples) {
    const bool growing = workload == BookCase::Growing;
    const auto orders = make_orders(growing ? count : config.book_size, levels, false);
    const auto indices = shuffled_indices(orders.size());
    order_book book;
    if (!growing) {
        for (const auto& order : orders) {
            book.add_order(order);
        }
    }
    const Order* best_buy = book.best_order(Side::BUY);
    const Order* best_sell = book.best_order(Side::SELL);
    std::vector<Quantity> depths(2 * levels, 0);
    if (!growing) {
        for (const auto& order : orders) {
            depths[(order.side == Side::BUY ? 0 : levels) + order.price - 1000] += order.size;
        }
    }

    for (std::size_t i = 0; i < count; ++i) {
        const auto& order = orders[growing ? i : indices[i % indices.size()]];
        switch (workload) {
        case BookCase::Growing:
        case BookCase::Existing:
        case BookCase::NewLevel: {
            Order incoming = order;
            if (!growing) {
                incoming.id = config.book_size + 1;
            }
            if (workload == BookCase::NewLevel) {
                incoming.price = 1000 + levels;
            }
            const auto depth_index = (incoming.side == Side::BUY ? 0 : levels) + order.price - 1000;
            const auto depth = workload == BookCase::NewLevel ? 0 : depths[depth_index];
            record(samples, i, [&] { book.add_order(incoming); }, [&] {
                require(book.contains(incoming.id), "Insertion did not index the order");
                require(book.level_depth(incoming.side, incoming.price) == depth + incoming.size,
                        "Insertion produced incorrect depth");
            });
            if (!growing) {
                require(book.cancel_order(incoming.id), "Cannot restore insertion fixture");
            } else {
                depths[depth_index] += incoming.size;
            }
            break;
        }
        case BookCase::Cancel:
            record(samples, i, [&] { return book.cancel_order(order.id); }, [&](bool cancelled) {
                require(cancelled && !book.contains(order.id), "Cancellation did not remove order");
            });
            book.add_order(order);
            break;
        case BookCase::Partial:
        case BookCase::Full: {
            const Quantity quantity = workload == BookCase::Full ? order.size : 1;
            const auto depth = depths[(order.side == Side::BUY ? 0 : levels) + order.price - 1000];
            record(samples, i, [&] { book.consume_order(order.id, quantity); }, [&] {
                require(book.contains(order.id) == (quantity < order.size), "Incorrect consumption result");
                require(book.level_depth(order.side, order.price) == depth - quantity,
                        "Consumption produced incorrect depth");
            });
            if (workload == BookCase::Partial) {
                require(book.cancel_order(order.id), "Cannot restore partial consumption fixture");
            }
            book.add_order(order);
            break;
        }
        case BookCase::Best: {
            const auto* expected = order.side == Side::BUY ? best_buy : best_sell;
            record(samples, i, [&] { return book.best_order(order.side); }, [&](const Order* best) {
                require(best == expected && best != nullptr, "Incorrect best order");
            });
            break;
        }
        case BookCase::Hit:
        case BookCase::Miss: {
            const bool hit = workload == BookCase::Hit;
            const Price price = hit ? order.price : order.price + levels;
            const Quantity expected = hit
                ? depths[(order.side == Side::BUY ? 0 : levels) + order.price - 1000] : 0;
            record(samples, i, [&] { return book.level_depth(order.side, price); }, [&](Quantity depth) {
                require(depth == expected, "Incorrect depth lookup");
            });
            break;
        }
        }
    }
}

enum class EngineCase { Rest, Cancel, OneFill, ManyFills };

void run_engine(const Config& config, EngineCase workload, std::size_t levels,
                std::size_t count, std::vector<double>* samples) {
    const auto orders = make_orders(config.book_size, levels, true);
    const auto indices = shuffled_indices(orders.size());
    MatchingEngine engine;
    for (const auto& order : orders) {
        require(engine.add_order(order).empty(), "Background orders unexpectedly crossed");
    }
    const auto fills = workload == EngineCase::ManyFills ? config.fills : 1;
    // Makers sit strictly inside the background spread, so only they can fill.
    std::vector<Order> makers;
    makers.reserve(fills);
    for (std::size_t j = 0; j < fills; ++j) {
        makers.push_back({1000 + static_cast<Price>(2 * levels + j % levels),
                          config.book_size + j + 1, 1, Side::SELL});
    }
    auto ascending = shuffled_indices(fills);
    auto descending = ascending;
    auto earlier = [&](std::size_t left, std::size_t right, bool buy) {
        if (makers[left].price != makers[right].price) {
            return buy ? makers[left].price > makers[right].price
                       : makers[left].price < makers[right].price;
        }
        return left < right;
    };
    std::sort(ascending.begin(), ascending.end(), [&](auto a, auto b) { return earlier(a, b, false); });
    std::sort(descending.begin(), descending.end(), [&](auto a, auto b) { return earlier(a, b, true); });
    Timestamp sequence = 0;

    for (std::size_t i = 0; i < count; ++i) {
        const auto& order = orders[indices[i % indices.size()]];
        if (workload == EngineCase::Cancel) {
            record(samples, i, [&] { return engine.cancel_order(order.id); }, [&](bool cancelled) {
                require(cancelled, "Engine cancellation failed");
            });
            require(engine.add_order(order).empty(), "Restoring cancelled order generated trades");
        } else if (workload == EngineCase::Rest) {
            Order incoming = order;
            incoming.id = config.book_size + 1;
            record(samples, i, [&] { return engine.add_order(incoming); }, [&](const auto& trades) {
                require(trades.empty(), "Resting request unexpectedly matched");
            });
            require(engine.cancel_order(incoming.id), "Resting request did not enter the book");
        } else {
            const bool buy = i % 2 == 0;
            for (auto& maker : makers) {
                maker.side = buy ? Side::SELL : Side::BUY;
                require(engine.add_order(maker).empty(), "Maker unexpectedly matched during setup");
            }
            const Order incoming{
                1000 + static_cast<Price>(buy ? 3 * levels - 1 : 2 * levels),
                config.book_size + fills + 1, static_cast<Quantity>(fills),
                buy ? Side::BUY : Side::SELL};
            const auto& expected = buy ? ascending : descending;
            record(samples, i, [&] { return engine.add_order(incoming); }, [&](const auto& trades) {
                require(trades.size() == fills, "Request produced the wrong number of fills");
                for (std::size_t j = 0; j < fills; ++j) {
                    const auto& maker = makers[expected[j]];
                    const auto& trade = trades[j];
                    require(trade.maker_id == maker.id && trade.taker_id == incoming.id
                                && trade.price == maker.price && trade.quantity == 1
                                && trade.timestamp == ++sequence,
                            "Incorrect trade contents or price-time priority");
                }
            });
            require(!engine.cancel_order(incoming.id), "Filled request left a resting remainder");
        }
    }
}

bool number(std::string_view text, std::size_t& result, std::size_t minimum, std::size_t maximum) {
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
    return error == std::errc{} && end == text.data() + text.size()
        && result >= minimum && result <= maximum;
}

void usage(std::ostream& output) {
    output << "Usage: order_latency_benchmark [options]\n"
           << "  --samples=N     measured samples per case (default 100000, max 10000000)\n"
           << "  --book-size=N   initial orders in steady-state cases (default 10000, max 1000000)\n"
           << "  --fills=N       fills per many-fill request (default 32, range 2..1024)\n"
           << "  --warmup=N      discarded samples on a separate fixture (default 1000, max 1000000)\n"
           << "  --filter=TEXT   select cases containing TEXT; timing baseline always included\n"
           << "  --out=PREFIX    report path prefix; writes PREFIX.txt and PREFIX.json\n"
           << "  --list          list selected cases without running or writing reports\n"
           << "  --help          display this help\n";
}

Config parse(int argc, char** argv) {
    Config config;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--list") {
            config.list = true;
            continue;
        }
        const auto equal = argument.find('=');
        if (equal == std::string_view::npos) {
            throw std::invalid_argument("Expected --option=value: " + std::string(argument));
        }
        const auto name = argument.substr(0, equal);
        const auto value = argument.substr(equal + 1);
        bool valid = false;
        if (name == "--samples") valid = number(value, config.samples, 1, 10000000);
        else if (name == "--book-size") valid = number(value, config.book_size, 1, 1000000);
        else if (name == "--fills") valid = number(value, config.fills, 2, 1024);
        else if (name == "--warmup") valid = number(value, config.warmup, 0, 1000000);
        else if (name == "--filter") { config.filter = value; valid = true; }
        else if (name == "--out") { config.output = std::string(value); valid = !value.empty(); }
        if (!valid) {
            throw std::invalid_argument("Unknown option or invalid value: " + std::string(argument));
        }
    }
    return config;
}

void print_header(std::ostream& output, const Config& config, const std::string& started) {
    output << "Per-operation latency report; started (UTC): " << started << '\n'
           << "Samples/case: " << config.samples << "; warmup: " << config.warmup
           << "; initial book orders: " << config.book_size << "; many-fill count: " << config.fills << '\n'
           << "Raw steady_clock nanoseconds; timing/optimization-barrier overhead included, not subtracted.\n"
           << "Setup, restoration, validation, sample writes, and caller trade-vector destruction excluded.\n"
           << "Percentiles use nearest rank across individual calls/requests; matching is per request, not per fill.\n"
           << "Fixture restoration warms caches/allocators. No queueing or network latency is measured.\n";
#ifdef NDEBUG
    output << "Build: Release (NDEBUG); ";
#else
    output << "Build: assertions enabled; use Release for performance measurements; ";
#endif
    output << "logical CPUs: " << std::thread::hardware_concurrency() << '\n';
    output << std::left << std::setw(36) << "Case (price range)" << std::right
           << std::setw(12) << "Samples" << std::setw(14) << "p50 ns" << std::setw(14) << "p95 ns"
           << std::setw(14) << "p99 ns" << std::setw(14) << "max ns" << '\n';
}

void print_row(std::ostream& output, const Result& result) {
    const auto name = result.name + (result.price_range ? "/" + std::to_string(result.price_range) : "");
    const auto& value = result.latency;
    output << std::left << std::setw(36) << name << std::right << std::setw(12) << value.samples
           << std::fixed << std::setprecision(1) << std::setw(14) << value.p50_ns << std::setw(14) << value.p95_ns
           << std::setw(14) << value.p99_ns << std::setw(14) << value.max_ns << '\n';
}

void write_json(std::ostream& output, const Config& config, const std::string& started,
                const std::vector<Result>& results) {
    output << std::setprecision(17)
           << "{\n  \"started_utc\": " << std::quoted(started)
           << ",\n  \"time_unit\": \"ns\",\n  \"percentile_method\": \"nearest_rank\","
           << "\n  \"timing_overhead_subtracted\": false,\n  \"seed\": 42,"
           << "\n  \"samples_per_case\": " << config.samples
           << ",\n  \"warmup_samples_per_case\": " << config.warmup
           << ",\n  \"book_size\": " << config.book_size << ",\n  \"many_fill_count\": " << config.fills
           << ",\n  \"logical_cpus\": " << std::thread::hardware_concurrency()
           << ",\n  \"clock_nominal_tick_ns\": " << 1e9 * Clock::period::num / Clock::period::den;
#ifdef NDEBUG
    output << ",\n  \"assertions_enabled\": false";
#else
    output << ",\n  \"assertions_enabled\": true";
#endif
    output << ",\n  \"results\": [\n";
    for (std::size_t i = 0; i < results.size(); ++i) {
        const auto& row = results[i];
        const auto& value = row.latency;
        output << "    {\"name\": " << std::quoted(row.name)
               << ", \"price_range\": " << row.price_range
               << ", \"initial_orders_before_first_timed_call\": " << row.initial_orders
               << ", \"fixture_profile\": " << std::quoted(row.name == "book/add/growing"
                    ? "growing" : row.name == "timing/baseline" ? "empty_call" : "restored_between_samples")
               << ", \"trades_per_sample\": " << row.trades_per_sample
               << ", \"samples\": " << value.samples << ", \"p50_ns\": " << value.p50_ns
               << ", \"p95_ns\": " << value.p95_ns << ", \"p99_ns\": " << value.p99_ns
               << ", \"max_ns\": " << value.max_ns << '}' << (i + 1 == results.size() ? "\n" : ",\n");
    }
    output << "  ]\n}\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--help") {
                usage(std::cout);
                return 0;
            }
        }
        Config config = parse(argc, argv);
        const auto now = std::chrono::system_clock::now();
        const auto timestamp = std::chrono::system_clock::to_time_t(now);
        std::ostringstream date;
        date << std::put_time(std::gmtime(&timestamp), "%Y-%m-%dT%H:%M:%SZ");
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        if (config.output.empty()) {
            config.output = std::filesystem::path(CLOB_BENCHMARK_REPORT_DIR)
                / ("order_latency_report_" + std::to_string(milliseconds));
        }

        struct Case {
            const char* name;
            BookCase workload;
        };
        constexpr Case book_cases[]{
            {"book/add/growing", BookCase::Growing}, {"book/add/existing-level", BookCase::Existing},
            {"book/add/new-level", BookCase::NewLevel}, {"book/cancel", BookCase::Cancel},
            {"book/consume/partial", BookCase::Partial}, {"book/consume/full", BookCase::Full},
            {"book/best-order", BookCase::Best}, {"book/depth/hit", BookCase::Hit}, {"book/depth/miss", BookCase::Miss}};
        const std::pair<const char*, EngineCase> engine_cases[]{
            {"engine/rest", EngineCase::Rest}, {"engine/cancel", EngineCase::Cancel},
            {"engine/one-fill", EngineCase::OneFill}, {"engine/many-fills", EngineCase::ManyFills}};
        auto selected = [&](std::string_view name) { return name.find(config.filter) != std::string_view::npos; };
        bool matched = false;
        for (const auto& item : book_cases) matched |= selected(item.name);
        for (const auto& item : engine_cases) matched |= selected(item.first);
        if (!matched) {
            throw std::invalid_argument("Filter did not match any workload");
        }

        std::ofstream text_file;
        std::ofstream json_file;
        if (!config.list) {
            if (!config.output.parent_path().empty()) {
                std::filesystem::create_directories(config.output.parent_path());
            }
            text_file.open(config.output.string() + ".txt");
            json_file.open(config.output.string() + ".json");
            if (!text_file || !json_file) {
                throw std::runtime_error("Cannot open latency report files");
            }
            print_header(std::cout, config, date.str());
        }

        std::vector<Result> results;
        auto run = [&](std::string name, std::size_t levels, std::size_t initial_orders,
                       std::size_t trades, auto workload) {
            if (config.list) {
                std::cout << name << (levels ? "/" + std::to_string(levels) : "") << '\n';
                return;
            }
            std::vector<double> samples(config.samples);
            if (config.warmup) workload(config.warmup, static_cast<std::vector<double>*>(nullptr));
            workload(config.samples, &samples);
            results.push_back({std::move(name), levels, initial_orders, trades, latency::summarize(std::move(samples))});
            print_row(std::cout, results.back());
            std::cout.flush();
        };
        run("timing/baseline", 0, 0, 0, [](std::size_t count, std::vector<double>* samples) {
            for (std::size_t i = 0; i < count; ++i) {
                record(samples, i, [] { return std::uint64_t{0}; }, [](auto) {});
            }
        });
        for (const auto& item : book_cases) {
            if (!selected(item.name)) continue;
            for (std::size_t levels : {16u, 1024u}) {
                run(item.name, levels, item.workload == BookCase::Growing ? 0 : config.book_size, 0,
                    [&](auto count, auto* samples) { run_book(config, item.workload, levels, count, samples); });
            }
        }
        for (const auto& [name, workload] : engine_cases) {
            if (!selected(name)) continue;
            for (std::size_t levels : {16u, 1024u}) {
                const auto fills = workload == EngineCase::ManyFills ? config.fills
                    : workload == EngineCase::OneFill ? 1 : 0;
                run(name, levels, config.book_size + fills, fills,
                    [&](auto count, auto* samples) { run_engine(config, workload, levels, count, samples); });
            }
        }
        if (!config.list) {
            print_header(text_file, config, date.str());
            for (const auto& row : results) print_row(text_file, row);
            write_json(json_file, config, date.str(), results);
            text_file.close();
            json_file.close();
            if (!text_file || !json_file) throw std::runtime_error("Failed to write latency reports");
            std::cout << "Reports saved: " << config.output.string() << ".txt and .json\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Latency benchmark failed: " << error.what() << '\n';
        return 1;
    }
}
