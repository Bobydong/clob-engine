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
    auto percentile = [&](std::size_t percent) {
        const auto rank = (samples.size() / 100) * percent
            + ((samples.size() % 100) * percent + 99) / 100;
        return samples[rank - 1];
    };
    return {samples.size(), percentile(50), percentile(95), percentile(99), samples.back()};
}

}
