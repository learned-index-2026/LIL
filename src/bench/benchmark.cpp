#include "benchmark.hpp"

#include "process.hpp"
#include "report.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace lil::bench {

BenchmarkResult runBenchmark(const Options& options, std::ostream& log) {
    const auto keys = makeKeyset(options.keyset, options.input, &log);
    const auto initial = makeInitialMask(keys.size(), KeysetOptions::SEED);
    BenchmarkResult result;
    result.initialSize = static_cast<std::size_t>(std::count(initial.begin(), initial.end(), true));
    result.keysChecksum = keyChecksum(keys);
    result.initialChecksum = initialChecksum(keys, initial);
    for (const auto name : options.indexes) {
        result.indexes.push_back({name});
    }

    // Share each workload across indexes, then release it before generating the next one.
    for (std::size_t p = 0; p < PROFILES.size(); ++p) {
        const auto profile = PROFILES[p];
        const auto workload = generateWorkload(keys,
                                               initial,
                                               options.distribution.type,
                                               profile.mix,
                                               options.queries,
                                               KeysetOptions::SEED,
                                               options.layout,
                                               profile.readMode);
        const auto checksum = queryChecksum(workload);
        printAttempts(log, workload);
        for (auto& index : result.indexes) {
            logInfo(&log, "Индекс ", index.index);
            auto& row = index.profiles[p];
            row.queriesChecksum = checksum;
            row.readCount = workload.reads.size();
            row.expected = workload.expected;
            const auto create = [&] {
                return makeIndex(index.index);
            };
            for (std::size_t i = 0; i < REPEATS; ++i) {
                const auto sample = runInChild([&] {
                    return runOnce(create, keys, initial, workload);
                });
                if (!sample || !sample->hasMeasurement() || sample->queryCount != options.queries) {
                    printRepeatResult(log, i + 1, REPEATS, sample);
                    throw std::runtime_error("Measurement failed for " + std::string(index.index));
                }
                row.repeats[i] = *sample;
                const auto& first = result.indexes.front();
                if (sample->answersChecksum != first.profiles[p].repeats.front().answersChecksum) {
                    const auto mode = profile.readMode == ReadMode::FIND ? "find" : "lower_bound";
                    throw std::runtime_error("Answer checksum mismatch (" + std::string(mode) +
                                             "): " + std::string(index.index) + " #" + std::to_string(i + 1) + " vs " +
                                             std::string(first.index) + " #1");
                }
                printRepeatResult(log, i + 1, REPEATS, sample);
            }
        }
    }
    return result;
}

} // namespace lil::bench
