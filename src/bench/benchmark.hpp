#pragma once

#include "measurement.hpp"
#include "options.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string_view>
#include <vector>

namespace lil::bench {

struct ProfileResult {
    std::uint64_t queriesChecksum = 0;
    std::size_t readCount = 0;
    Outcomes expected{};
    std::array<Result, REPEATS> repeats{};
};

struct IndexResult {
    std::string_view index;
    std::array<ProfileResult, PROFILES.size()> profiles{};
};

struct BenchmarkResult {
    std::size_t initialSize = 0;
    std::uint64_t keysChecksum = 0;
    std::uint64_t initialChecksum = 0;
    std::vector<IndexResult> indexes;
};

BenchmarkResult runBenchmark(const Options& options, std::ostream& log);

} // namespace lil::bench
