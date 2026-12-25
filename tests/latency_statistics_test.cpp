#include "latency_statistics.hpp"

#include <cassert>
#include <limits>
#include <numeric>

int main() {
    using clob::latency::summarize;
    std::vector<double> values(100);
    std::iota(values.rbegin(), values.rend(), 1.0);
    auto result = summarize(values);
    assert(result.samples == 100);
    assert(result.p50_ns == 50 && result.p95_ns == 95);
    assert(result.p99_ns == 99 && result.max_ns == 100);

    values.push_back(10000);
    result = summarize(values);
    assert(result.p50_ns == 51 && result.p95_ns == 96);
    assert(result.p99_ns == 100 && result.max_ns == 10000);

    result = summarize({9, 1});
    assert(result.p50_ns == 1 && result.p95_ns == 9 && result.p99_ns == 9);
    result = summarize({7});
    assert(result.samples == 1 && result.p50_ns == 7 && result.max_ns == 7);
    result = summarize({0, 0, 0});
    assert(result.p50_ns == 0 && result.p99_ns == 0 && result.max_ns == 0);

    for (auto invalid : {std::vector<double>{}, std::vector<double>{-1},
                         std::vector<double>{std::numeric_limits<double>::infinity()},
                         std::vector<double>{std::numeric_limits<double>::quiet_NaN()}}) {
        bool rejected = false;
        try {
            summarize(invalid);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    }
}
