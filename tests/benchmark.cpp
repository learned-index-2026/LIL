#include "benchmark.hpp"
#include "cli.hpp"
#include "measurement.hpp"
#include "process.hpp"
#include "report.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>

namespace {
using namespace lil;
using namespace lil::bench;

TEST(Keysets, OrderUniquenessAndReproducibility) {
    KeysetOptions options;
    options.size = 2000;
    for (const auto name : {"uniform32", "linear32", "uniform64", "normal64", "lognormal64", "linear64"}) {
        SCOPED_TRACE(name);
        const auto info = findKeyset(name);
        const auto keys = makeKeyset(info, options);
        ASSERT_EQ(keys.size(), options.size);
        EXPECT_EQ(keys, makeKeyset(info, options));
        EXPECT_EQ(std::adjacent_find(keys.begin(), keys.end(), std::greater_equal<Key>()), keys.end());
    }
}

TEST(Workloads, SameInputsAndFinalSizeForBothReadModes) {
    const auto keys = generateUniform(2000, KeyWidth::UINT32);
    const auto mask = makeInitialMask(keys.size());
    const auto create = [] {
        return makeIndex("map");
    };
    constexpr std::size_t QUERIES = 1000;
    for (const auto& distribution : DISTRIBUTION_NAMES) {
        SCOPED_TRACE(distribution.name);
        for (const auto layout : {Layout::SHUFFLED, Layout::LEFT, Layout::RIGHT}) {
            if (layout != Layout::SHUFFLED && distribution.type == Distribution::UNIFORM) {
                continue;
            }
            for (const auto mix : {Mix::READ_ONLY, Mix::MIXED_80_10_10}) {
                const auto generate = [&](ReadMode mode) {
                    return generateWorkload(keys, mask, distribution.type, mix, QUERIES, 733, layout, mode);
                };
                const auto find = generate(ReadMode::FIND);
                const auto bound = generate(ReadMode::LOWER_BOUND);
                EXPECT_EQ(find.operations, bound.operations);
                EXPECT_EQ(find.reads, bound.reads);
                EXPECT_EQ(find.inserts, bound.inserts);
                EXPECT_EQ(find.removes, bound.removes);
                const auto writes = mix == Mix::READ_ONLY ? 0 : QUERIES / 10;
                EXPECT_EQ(find.inserts.size(), writes);
                EXPECT_EQ(find.removes.size(), writes);
                EXPECT_EQ(find.reads.size(), QUERIES - 2 * writes);
                EXPECT_EQ(find.expected.next, 0U);
                EXPECT_EQ(find.expected.exact, bound.expected.exact);
                EXPECT_EQ(find.expected.missing, bound.expected.missing + bound.expected.next);
                EXPECT_EQ(bound.expected.exact + bound.expected.next + bound.expected.missing, bound.reads.size());
                EXPECT_TRUE(runOnce(create, keys, mask, find).valid);
                EXPECT_TRUE(runOnce(create, keys, mask, bound).valid);
            }
        }
    }
}

TEST(Workloads, OutcomesFollowChangingMembership) {
    const Keyset keys{10, 20, 30, 40, 50};
    const auto mask = makeInitialMask(keys.size(), 1866);
    std::set<Key> present;
    for (const auto& entry : makeEntries(keys, mask)) {
        present.insert(entry.first);
    }
    ASSERT_EQ(present.size(), 2U);
    const auto workload = generateWorkload(keys,
                                           mask,
                                           Distribution::UNIFORM,
                                           Mix::MIXED_80_10_10,
                                           1000,
                                           1866,
                                           Layout::SHUFFLED,
                                           ReadMode::LOWER_BOUND);
    auto read = workload.reads.begin();
    auto insert = workload.inserts.begin();
    auto remove = workload.removes.begin();
    Outcomes replay;
    for (const auto op : workload.operations) {
        if (op == Operation::READ) {
            const auto key = *read++;
            const auto it = present.lower_bound(key);
            if (it == present.end()) {
                ++replay.missing;
            } else if (*it == key) {
                ++replay.exact;
            } else {
                ++replay.next;
            }
        } else if (op == Operation::INSERT) {
            replay.inserted += present.insert(insert++->first).second;
        } else {
            replay.removed += present.erase(*remove++);
        }
    }
    const auto& expected = workload.expected;
    EXPECT_EQ(expected.exact, replay.exact);
    EXPECT_EQ(expected.next, replay.next);
    EXPECT_EQ(expected.missing, replay.missing);
    EXPECT_GT(expected.next, 0U);
    EXPECT_GT(expected.missing, 0U);
    EXPECT_EQ(expected.inserted, replay.inserted);
    EXPECT_EQ(expected.duplicate, 100 - replay.inserted);
    EXPECT_EQ(expected.removed, replay.removed);
    EXPECT_EQ(expected.absent, 100 - replay.removed);
    EXPECT_EQ(workload.expectedFinalSize, present.size());
}

TEST(Benchmark, SummaryAveragesRatesAndMeasuresSpreadWithinEachPair) {
    const auto sample = [](std::size_t count) {
        return Result{{}, std::chrono::seconds(10), count, 0, true};
    };
    const auto page = summarize({sample(98), sample(102), sample(58), sample(62)});
    const auto stable = summarize({sample(100), sample(100), sample(60), sample(60)});
    const auto pair = summarize({sample(98), sample(102)});
    if (!page || !stable || !pair) {
        FAIL() << "Missing summary for valid measurements";
    }
    EXPECT_DOUBLE_EQ(page->operationsPerSecond, 8);
    EXPECT_NEAR(page->spreadPercent, 2.5, 1e-12);
    EXPECT_DOUBLE_EQ(stable->spreadPercent, 0);
    EXPECT_NEAR(pair->spreadPercent, 2, 1e-12);
}

TEST(Benchmark, RejectUnexpectedFinalSize) {
    const auto keys = generateUniform(200, KeyWidth::UINT64);
    const auto mask = makeInitialMask(keys.size());
    auto workload = generateWorkload(keys, mask, Distribution::UNIFORM, Mix::MIXED_80_10_10, 1000);
    ++workload.expectedFinalSize;
    const auto result = runOnce(
            [] {
                return makeIndex("map");
            },
            keys,
            mask,
            workload);
    EXPECT_FALSE(result.hasMeasurement());
}

// Change one answer while keeping the queries and final size identical.
struct ScriptedIndex final : Index {
    Entry entry{};
    bool found = true;
    bool inserted = false;
    bool removed = false;

    void build(std::vector<Entry>) override {}
    bool find(Key, Value& result) override {
        result = entry.second;
        return found;
    }
    bool lower_bound(Key, Entry& result) override {
        result = entry;
        return found;
    }
    bool insert(Key, Value) override {
        return inserted;
    }
    bool remove(Key) override {
        return removed;
    }
    std::size_t size() const override {
        return 0;
    }
    std::string id() const override {
        return "scripted";
    }
};

TEST(Benchmark, ChecksumUsesActualAnswersAndIgnoresOutputsOnMiss) {
    ScriptedIndex index;
    Workload workload;
    workload.reads = {0};
    const auto checksum = [&] {
        const auto create = [&] {
            return std::make_unique<ScriptedIndex>(index);
        };
        return runOnce(create, {0}, {false}, workload).answersChecksum;
    };
    for (auto mode : {ReadMode::FIND, ReadMode::LOWER_BOUND}) {
        workload.readMode = mode;
        index.entry = {0, 0};
        index.found = true;
        const auto zero = checksum();
        index.found = false;
        const auto miss = checksum();
        EXPECT_NE(zero, miss);
        index.entry = {1, 2};
        EXPECT_EQ(miss, checksum());
        index.found = true;
        index.entry = {0, 2};
        EXPECT_NE(zero, checksum());
        if (mode == ReadMode::LOWER_BOUND) {
            index.entry = {1, 0};
            EXPECT_NE(zero, checksum());
        }
    }
    workload.operations = {Operation::INSERT, Operation::READ, Operation::REMOVE};
    workload.inserts = {{0, 3}};
    workload.removes = {0};
    const auto unchanged = checksum();
    index.inserted = true;
    const auto inserted = checksum();
    EXPECT_NE(unchanged, inserted);
    index.inserted = false;
    index.removed = true;
    EXPECT_NE(unchanged, checksum());
    EXPECT_NE(inserted, checksum());
    index.removed = false;
    std::swap(workload.operations.front(), workload.operations.back());
    EXPECT_NE(unchanged, checksum());
}

TEST(Benchmark, FailedMeasurementsHaveNoSummary) {
    Result valid;
    valid.valid = true;
    valid.queryTime = std::chrono::seconds(1);
    valid.queryCount = 100;
    EXPECT_FALSE(summarize({valid}));
    EXPECT_FALSE(summarize({valid, Result{}}));
    EXPECT_FALSE(summarize({valid, valid, valid}));
    EXPECT_FALSE(runInChild([]() -> Result {
        throw std::runtime_error("index failure");
    }));
}

TEST(Options, SizeAndOperationCountAreIndependent) {
    const auto standard = parseOptions({});
    EXPECT_EQ(standard.indexes, (std::vector<std::string_view>{"student"}));
    EXPECT_EQ(standard.keyset.name, "books64");
    EXPECT_EQ(standard.distribution.type, Distribution::UNIFORM);
    EXPECT_EQ(standard.input.size, 200'000'000U);
    EXPECT_EQ(standard.queries, 100'000'000U);

    const auto small = parseOptions({"--size", "31"});
    EXPECT_EQ(small.input.size, 31U);
    EXPECT_EQ(small.queries, 100'000'000U);
    const auto few = parseOptions({"--query", "20"});
    EXPECT_EQ(few.input.size, 200'000'000U);
    EXPECT_EQ(few.queries, 20U);
    const auto wiki = parseOptions({"-k", "wiki64"});
    EXPECT_EQ(wiki.input.size, 90'437'011U);
    EXPECT_EQ(wiki.queries, 100'000'000U);
    const auto selected = parseOptions({"--queries",
                                        "1000",
                                        "-i",
                                        "btree,student",
                                        "--size",
                                        "3",
                                        "--layout",
                                        "left",
                                        "-k",
                                        "wiki64",
                                        "-w",
                                        "xy99"});
    EXPECT_EQ(selected.indexes, (std::vector<std::string_view>{"btree", "student"}));
    EXPECT_EQ(selected.layout, Layout::LEFT);
    EXPECT_EQ(selected.input.size, 3U);
    EXPECT_EQ(selected.queries, 1000U);
}

TEST(Keysets, LinearSegmentCountFollowsSize) {
    for (const auto name : {"linear32", "linear64"}) {
        const auto full = parseOptions({"-k", name});
        EXPECT_EQ(full.input.segmentsFor(full.keyset), 100'000U);
        for (const auto size : {2U, 1999U, 2000U, 3999U, 4000U, 20000U}) {
            KeysetOptions input;
            input.size = size;
            EXPECT_EQ(input.segmentsFor(full.keyset), std::max(1U, size / 2000U));
            EXPECT_EQ(makeKeyset(full.keyset, input).size(), size);
        }
    }
}

TEST(Options, RejectInvalidExperiments) {
    for (const auto flag : {"--page",
                            "--tests-only",
                            "--full",
                            "--no-repeats",
                            "--segments",
                            "--mixed",
                            "--lower-bound",
                            "--seed",
                            "--unknown"}) {
        EXPECT_THROW(parseOptions({flag}), std::invalid_argument);
    }
    for (const auto name : {"unknown", "student,student", "map,", ",map", "map,,student"}) {
        EXPECT_THROW(parseOptions({"-i", name}), std::invalid_argument);
    }
    EXPECT_THROW(parseOptions({"-k", "books64,osm64"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"-w", "zipf,uniform"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--layout", "left"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"-w", "zipf", "--layout", "unknown"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"-i", "student", "--index", "map"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--query", "10", "--queries", "20"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--query", "13"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--query", "0"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--size", "1"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--size", "90437012", "-k", "wiki64"}), std::invalid_argument);
    EXPECT_THROW(parseOptions({"--size"}), std::invalid_argument);
}

TEST(Report, EachIndexHasItsOwnSummaryAndFourRows) {
    const auto options = parseOptions({"-i", "student,btree", "-k", "uniform32", "--size", "20", "--query", "10"});
    std::ostringstream log;
    auto result = runBenchmark(options, log);
    ASSERT_EQ(result.indexes.size(), 2U);
    ASSERT_EQ(result.initialSize, 10U);
    for (std::size_t p = 0; p < PROFILES.size(); ++p) {
        EXPECT_EQ(result.indexes[0].profiles[p].queriesChecksum, result.indexes[1].profiles[p].queriesChecksum);
        const auto checksum = result.indexes[0].profiles[p].repeats[0].answersChecksum;
        for (const auto& index : result.indexes) {
            for (const auto& sample : index.profiles[p].repeats) {
                EXPECT_EQ(sample.answersChecksum, checksum);
            }
        }
    }
    for (auto& index : result.indexes) {
        for (auto& profile : index.profiles) {
            for (auto& sample : profile.repeats) {
                sample.queryTime = std::chrono::microseconds(index.index == "student" ? 1 : 5);
            }
        }
        index.profiles[1].repeats[0].queryTime *= 2;
        index.profiles[1].repeats[1].queryTime *= 2;
    }
    std::ostringstream csv;
    printReport(csv, log, options, result);
    EXPECT_NE(log.str().find("student\t10.000 ±0.00%\t5.000 ±0.00%\t7.500 ±0.00%"), std::string::npos);
    EXPECT_NE(log.str().find("btree\t2.000 ±0.00%\t1.000 ±0.00%\t1.500 ±0.00%"), std::string::npos);
    std::istringstream lines(csv.str());
    std::string line;
    ASSERT_TRUE(std::getline(lines, line));
    EXPECT_EQ(line,
              "keyset,size,initial,queries,seed,segments,distribution,mix,layout,index,repeat,repeats,status,"
              "build_s,query_s,final_size,keys_checksum,queries_checksum,initial_checksum,read_mode,reads,"
              "expected_exact,expected_next,expected_missing,expected_inserted,expected_duplicate,expected_removed,"
              "expected_absent,answers_checksum");
    for (const auto name : options.indexes) {
        for (int i = 0; i < 4; ++i) {
            ASSERT_TRUE(std::getline(lines, line));
            EXPECT_EQ(line.find("uniform32,20,10,10,1866,0,uniform,"), 0U);
            EXPECT_NE(line.find("," + std::string(name) + "," + std::to_string(i % 2 + 1) + ",2,OK,"),
                      std::string::npos);
            EXPECT_NE(line.find(i < 2 ? ",find,10," : ",lower_bound,8,"), std::string::npos);
            EXPECT_EQ(line.substr(line.rfind(',') + 1),
                      std::to_string(result.indexes[0].profiles[i / 2].repeats[i % 2].answersChecksum));
        }
    }
    EXPECT_FALSE(std::getline(lines, line));
    result.indexes[1].profiles[1].repeats[1] = {};
    std::ostringstream incomplete;
    EXPECT_THROW(printReport(incomplete, log, options, result), std::runtime_error);
    EXPECT_TRUE(incomplete.str().empty());
}

} // namespace
