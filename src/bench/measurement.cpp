#include "measurement.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace lil::bench {

bool Result::hasMeasurement() const {
    return valid && queryCount > 0 && queryTime.count() > 0 && std::isfinite(queryTime.count()) &&
           buildTime.count() >= 0 && std::isfinite(buildTime.count());
}

namespace {

using Clock = std::chrono::steady_clock;

Clock::duration measureBuild(Index& index, std::vector<Entry>&& entries) {
    const auto start = Clock::now();
    index.build(std::move(entries));
    return Clock::now() - start;
}

enum class Method : std::uint8_t { FIND = 1, LOWER_BOUND, INSERT, REMOVE };

struct Answers {
    std::uint64_t checksum = 0;

    void add(std::uint64_t word) {
        checksum = checksum * CHECKSUM_MULTIPLIER + word;
    }

    void record(Method method, bool success) {
        add(2 * static_cast<std::uint64_t>(method) + success);
    }

    template <ReadMode Mode> void read(Index& index, Key key) {
        // A miss leaves the output unspecified. Only successful reads contribute data.
        if constexpr (Mode == ReadMode::FIND) {
            Value value{};
            const bool found = index.find(key, value);
            record(Method::FIND, found);
            add(found ? value : 0);
        } else {
            Entry entry{};
            const bool found = index.lower_bound(key, entry);
            record(Method::LOWER_BOUND, found);
            add(found ? entry.first : 0);
            add(found ? entry.second : 0);
        }
    }
};

template <ReadMode Mode> Result measureReadOnly(Index& index, std::vector<Entry>&& entries, const Workload& workload) {
    const auto buildTime = measureBuild(index, std::move(entries));
    Answers answers;
    const auto queryStart = Clock::now();
    for (const Key key : workload.reads) {
        answers.read<Mode>(index, key);
    }
    const auto queryTime = Clock::now() - queryStart;

    const auto finalSize = index.size();
    return {buildTime,
            queryTime,
            workload.reads.size(),
            finalSize,
            finalSize == workload.expectedFinalSize,
            answers.checksum};
}

template <ReadMode Mode> Result measureMixed(Index& index, std::vector<Entry>&& entries, const Workload& workload) {
    const auto buildTime = measureBuild(index, std::move(entries));
    auto nextRead = workload.reads.begin();
    auto nextInsert = workload.inserts.begin();
    auto nextRemove = workload.removes.begin();
    Answers answers;
    const auto queryStart = Clock::now();
    for (const auto operation : workload.operations) {
        switch (operation) {
            case Operation::READ:
                answers.read<Mode>(index, *nextRead++);
                break;
            case Operation::INSERT: {
                const auto& [key, newValue] = *nextInsert++;
                answers.record(Method::INSERT, index.insert(key, newValue));
                break;
            }
            case Operation::REMOVE:
                answers.record(Method::REMOVE, index.remove(*nextRemove++));
                break;
        }
    }
    const auto queryTime = Clock::now() - queryStart;

    const auto finalSize = index.size();
    return {buildTime,
            queryTime,
            workload.operations.size(),
            finalSize,
            finalSize == workload.expectedFinalSize,
            answers.checksum};
}

Result runReadOnly(Index& index, std::vector<Entry> entries, const Workload& workload) {
    switch (workload.readMode) {
        case ReadMode::FIND:
            return measureReadOnly<ReadMode::FIND>(index, std::move(entries), workload);
        case ReadMode::LOWER_BOUND:
            return measureReadOnly<ReadMode::LOWER_BOUND>(index, std::move(entries), workload);
    }
    throw std::invalid_argument("Unknown read mode");
}

Result runMixed(Index& index, std::vector<Entry> entries, const Workload& workload) {
    switch (workload.readMode) {
        case ReadMode::FIND:
            return measureMixed<ReadMode::FIND>(index, std::move(entries), workload);
        case ReadMode::LOWER_BOUND:
            return measureMixed<ReadMode::LOWER_BOUND>(index, std::move(entries), workload);
    }
    throw std::invalid_argument("Unknown read mode");
}

} // namespace

Result
runOnce(const IndexFactory& createIndex, const Keyset& keys, const InitialMask& initial, const Workload& workload) {
    auto index = createIndex();
    if (!index) {
        throw std::invalid_argument("Index factory returned null");
    }
    const auto run = workload.operations.empty() ? runReadOnly : runMixed;
    return run(*index, makeEntries(keys, initial), workload);
}

std::optional<Summary> summarize(const std::vector<Result>& results) {
    if (results.size() != 2 && results.size() != 4) {
        return std::nullopt;
    }
    std::chrono::duration<double> buildTime{};
    double total = 0;
    double deviation = 0;
    double first = 0;
    for (std::size_t i = 0; i < results.size(); ++i) {
        const auto& result = results[i];
        if (!result.hasMeasurement()) {
            return std::nullopt;
        }
        buildTime += result.buildTime;
        const auto rate = static_cast<double>(result.queryCount) / result.queryTime.count();
        total += rate;
        // Each pair belongs to one profile. Never compare find with mixed.
        if (i % 2 == 0) {
            first = rate;
        } else {
            deviation += std::abs(rate - first);
        }
    }
    if (!std::isfinite(total) || total <= 0 || !std::isfinite(buildTime.count())) {
        return std::nullopt;
    }
    const auto count = static_cast<double>(results.size());
    return Summary{buildTime / count, total / count, deviation / total * 100};
}

} // namespace lil::bench
