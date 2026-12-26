#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace clob::latency {

struct Summary {
    std::size_t samples;
    double p50_ns;
    double p95_ns;
    double p99_ns;
    double p999_ns;
    double p9999_ns;
    double max_ns;
};

inline Summary summarize(std::vector<double> samples) {
    if (samples.empty()) {
        throw std::invalid_argument("Latency samples cannot be empty");
    }
    for (double sample : samples) {
        if (!std::isfinite(sample) || sample < 0) {
            throw std::invalid_argument("Latency samples must be finite and nonnegative");
        }
    }
    std::sort(samples.begin(), samples.end());
    auto percentile = [&](std::size_t numerator, std::size_t denominator) {
        // Integer nearest rank avoids rounding fractional percentiles.
        const auto rank = (samples.size() / denominator) * numerator
            + ((samples.size() % denominator) * numerator + denominator - 1) / denominator;
        return samples[rank - 1];
    };
    return {samples.size(), percentile(50, 100), percentile(95, 100), percentile(99, 100),
            percentile(999, 1000), percentile(9999, 10000), samples.back()};
}

}
