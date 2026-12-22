#include "clob.hpp"

#include <algorithm>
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
#include <vector>

using namespace clob;
using Clock = std::chrono::steady_clock;

#ifndef CLOB_BENCHMARK_REPORT_DIR
#define CLOB_BENCHMARK_REPORT_DIR "benchmarks"
#endif

// Printed after timing so lookup results remain observable.
std::uint64_t checksum = 0;

template<class Setup, class Work>
void measure(std::ostream& output, std::string_view name, std::size_t operations, int repeats,
             Setup setup, Work work) {
    std::vector<double> samples;
    // One untimed-result warmup, then independent fixtures for each sample.
    for (int repeat = -1; repeat < repeats; ++repeat) {
        order_book book;
        setup(book);
        auto start = Clock::now();
        std::uint64_t result = work(book);
        auto finish = Clock::now();
        checksum += result;
        if (repeat >= 0) {
            double ns = std::chrono::duration<double, std::nano>(finish - start).count();
            samples.push_back(ns / static_cast<double>(operations));
        }
    }
    std::sort(samples.begin(), samples.end());
    double median = samples[samples.size() / 2];
    if (samples.size() % 2 == 0) {
        median = (median + samples[samples.size() / 2 - 1]) / 2;
    }
    std::size_t p95_index = samples.size() - samples.size() / 20 - 1;
    output << std::left << std::setw(25) << name << std::right
              << std::setw(16) << std::fixed << std::setprecision(2) << median
              << std::setw(19) << samples[p95_index]
              << std::setw(15) << 1000.0 / median << '\n';
}

void run_suite(std::ostream& output, std::size_t count, std::size_t levels, int repeats) {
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

    output << "\nOrders: " << count << ", price range per side: " << levels
              << ", samples: " << repeats << '\n'
              << std::left << std::setw(25) << "Workload" << std::right
              << std::setw(16) << "median ns/op" << std::setw(19) << "p95 batch ns/op"
              << std::setw(15) << "M ops/sec" << '\n';

    measure(output, "add / growing book", count, repeats, empty, [&](order_book& book) {
        for (const auto& order : orders) {
            book.add_order(order);
        }
        return book.best_bid().value_or(0) + book.best_ask().value_or(0);
    });
    measure(output, "add / new price levels", count, repeats, empty, [&](order_book& book) {
        for (std::size_t i = 0; i < count; ++i) {
            book.add_order({static_cast<Price>(i), i + 1, 10, Side::BUY});
        }
        return book.best_bid().value_or(0);
    });
    measure(output, "cancel / shuffled IDs", count, repeats, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.cancel_order(orders[i].id);
        }
        return result;
    });
    measure(output, "consume / partial", count, repeats, populate, [&](order_book& book) {
        for (auto i : indices) {
            book.consume_order(orders[i].id, 1);
        }
        return book.best_order(orders.front().side)->size;
    });
    measure(output, "consume / full", count, repeats, populate, [&](order_book& book) {
        for (auto i : indices) {
            book.consume_order(orders[i].id, 10);
        }
        return book.best_bid().has_value() + book.best_ask().has_value();
    });
    measure(output, "best price", count, repeats, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            auto price = orders[i].side == Side::BUY ? book.best_bid() : book.best_ask();
            result += price.value_or(0);
        }
        return result;
    });
    measure(output, "best order", count, repeats, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            auto order = book.best_order(orders[i].side);
            result += order ? order->id : 0;
        }
        return result;
    });
    measure(output, "depth / hit", count, repeats, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.level_depth(orders[i].side, orders[i].price);
        }
        return result;
    });
    measure(output, "depth / miss", count, repeats, populate, [&](order_book& book) {
        std::uint64_t result = 0;
        for (auto i : indices) {
            result += book.level_depth(orders[i].side, orders[i].price + levels);
        }
        return result;
    });
    measure(output, "mixed / steady size", count * 5, repeats, populate, [&](order_book& book) {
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
    if (argc > 3 || (argc > 1 && !parse_positive(argv[1], count))
        || (argc > 2 && !parse_positive(argv[2], repeats))
        || count > 10000000 || repeats > 1000) {
        std::cerr << "Usage: order_book_benchmark [orders: 1..10000000] [samples: 1..1000]\n";
        return 1;
    }
    const auto started = std::chrono::system_clock::now();
    const auto timestamp = std::chrono::system_clock::to_time_t(started);
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        started.time_since_epoch()).count();
    const auto report_path = std::filesystem::path(CLOB_BENCHMARK_REPORT_DIR)
        / ("order_book_report_" + std::to_string(milliseconds) + ".txt");
    std::ofstream report_file(report_path);
    if (!report_file) {
        std::cerr << "Cannot create benchmark report: " << report_path << '\n';
        return 1;
    }

    std::ostringstream output;
    output << "Run started (UTC): " << std::put_time(std::gmtime(&timestamp), "%Y-%m-%d %H:%M:%S") << '\n'
              << "Order book benchmark; fixed seed 42; one warmup per workload.\n"
              << "Setup, input generation and book destruction excluded.\n"
              << "Percentiles describe batch averages, not individual operation latency.\n";
#ifdef NDEBUG
    output << "Build: NDEBUG enabled (use Release for performance measurements).\n";
#else
    output << "Build: assertions enabled; use a Release build for performance measurements.\n";
#endif
    run_suite(output, count, 16, static_cast<int>(repeats));
    run_suite(output, count, 1024, static_cast<int>(repeats));
    output << "\nChecksum: " << checksum << '\n';
    std::cout << output.str();
    report_file << output.str();
    report_file.close();
    if (!report_file) {
        std::cerr << "Failed to write benchmark report: " << report_path << '\n';
        return 1;
    }
    std::cout << "Report saved to: " << report_path << '\n';
}

