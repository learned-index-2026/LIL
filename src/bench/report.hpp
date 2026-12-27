#pragma once

#include "measurement.hpp"

#include <cstddef>
#include <optional>
#include <ostream>

namespace lil::bench {

struct Options;
struct BenchmarkResult;
struct SosdStats;
struct Workload;

template <class... Args> void logInfo(std::ostream* log, const Args&... args) {
    if (log) {
        ((*log << "[INFO] ") << ... << args) << '\n';
    }
}

void printSettings(std::ostream& out, const Options& options);
void printSosdStats(std::ostream& out, const SosdStats& stats, std::size_t count);
void printAttempts(std::ostream& out, const Workload& workload);
void printRepeatResult(std::ostream& log, std::size_t number, std::size_t repeats, const std::optional<Result>& result);

void printReport(std::ostream& out, std::ostream& log, const Options& options, const BenchmarkResult& result);

} // namespace lil::bench
