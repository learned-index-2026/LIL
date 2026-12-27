#include "report.hpp"

#include "benchmark.hpp"

#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace lil::bench {
namespace {

std::string_view layoutName(Layout layout) {
    switch (layout) {
        case Layout::SHUFFLED:
            return "shuffled";
        case Layout::LEFT:
            return "left";
        case Layout::RIGHT:
            return "right";
    }
    throw std::invalid_argument("Unknown rank layout");
}

std::string_view readName(ReadMode mode) {
    return mode == ReadMode::FIND ? "find" : "lower_bound";
}

std::string_view layoutFor(const Options& options) {
    return options.distribution.type == Distribution::UNIFORM ? "-" : layoutName(options.layout);
}

std::string metrics(std::chrono::duration<double> buildTime, double operationsPerSecond) {
    std::ostringstream text;
    text << std::fixed << std::setprecision(3) << "build_ms=" << buildTime.count() * 1000 << std::setprecision(0)
         << " ops/s=" << operationsPerSecond;
    return text.str();
}

std::string speed(const std::vector<Result>& samples) {
    const auto summary = summarize(samples);
    if (!summary) {
        throw std::runtime_error("Invalid measurements");
    }
    std::ostringstream text;
    text << std::fixed << std::setprecision(3) << summary->operationsPerSecond / 1'000'000 << " ±"
         << std::setprecision(2) << summary->spreadPercent << '%';
    return text.str();
}

} // namespace

void printSettings(std::ostream& out, const Options& options) {
    out << "[INFO] keyset=" << options.keyset.name << " size=" << options.input.size << " queries=" << options.queries
        << " distribution=" << options.distribution.name << " layout=" << layoutFor(options)
        << " seed=" << KeysetOptions::SEED << " repeats=" << REPEATS;
    if (const auto segments = options.input.segmentsFor(options.keyset)) {
        out << " segments=" << segments;
    }
    out << '\n';
}

void printSosdStats(std::ostream& out, const SosdStats& stats, std::size_t count) {
    logInfo(&out, "Обработано записей: ", stats.processedRecords, " из ", stats.totalRecords);
    logInfo(&out, "Прочитано уникальных ключей: ", count);
    logInfo(&out, "Пропущено дубликатов: ", stats.processedRecords - count);
    if (stats.processedRecords < stats.totalRecords) {
        logInfo(&out, "Загружен только префикс файла");
    }
}

void printAttempts(std::ostream& out, const Workload& workload) {
    logInfo(&out,
            "Подготовлено попыток: ",
            readName(workload.readMode),
            "=",
            workload.reads.size(),
            " insert=",
            workload.inserts.size(),
            " remove=",
            workload.removes.size());
}

void printRepeatResult(std::ostream& log,
                       std::size_t number,
                       std::size_t repeats,
                       const std::optional<Result>& result) {
    if (result && result->hasMeasurement()) {
        logInfo(&log,
                "Повтор ",
                number,
                '/',
                repeats,
                " OK ",
                metrics(result->buildTime, static_cast<double>(result->queryCount) / result->queryTime.count()));
        return;
    }
    log << "[ERROR] Повтор " << number << '/' << repeats << ": ";
    if (!result) {
        log << "нет результата дочернего процесса\n";
    } else {
        log << (result->valid ? "некорректный замер\n" : "не совпал итоговый размер индекса\n");
    }
}

namespace {

constexpr auto CSV_HEADER =
        "keyset,size,initial,queries,seed,segments,distribution,mix,layout,index,repeat,repeats,status,"
        "build_s,query_s,final_size,keys_checksum,queries_checksum,initial_checksum,read_mode,reads,"
        "expected_exact,expected_next,expected_missing,expected_inserted,expected_duplicate,expected_removed,"
        "expected_absent,answers_checksum\n";

} // namespace

void printReport(std::ostream& out, std::ostream& log, const Options& options, const BenchmarkResult& result) {
    std::ostringstream csv;
    csv << CSV_HEADER << std::setprecision(std::numeric_limits<double>::max_digits10);
    log << "\nСкорость, млн операций/с\nIndex\tRead-only\tMixed\t\tSummary\n";
    for (const auto& index : result.indexes) {
        log << index.index;
        std::vector<Result> all;
        for (std::size_t p = 0; p < PROFILES.size(); ++p) {
            const auto profile = PROFILES[p];
            const auto& row = index.profiles[p];
            const auto& expected = row.expected;
            const auto mix = profile.mix == Mix::READ_ONLY ? "readonly" : "80-10-10";
            for (std::size_t i = 0; i < row.repeats.size(); ++i) {
                const auto& sample = row.repeats[i];
                csv << options.keyset.name << ',' << options.input.size << ',' << result.initialSize << ','
                    << options.queries << ',' << KeysetOptions::SEED << ',' << options.input.segmentsFor(options.keyset)
                    << ',' << options.distribution.name << ',' << mix << ',' << layoutFor(options) << ',' << index.index
                    << ',' << i + 1 << ',' << REPEATS << ",OK," << sample.buildTime.count() << ','
                    << sample.queryTime.count() << ',' << sample.finalSize << ',' << result.keysChecksum << ','
                    << row.queriesChecksum << ',' << result.initialChecksum << ',' << readName(profile.readMode) << ','
                    << row.readCount << ',' << expected.exact << ',' << expected.next << ',' << expected.missing << ','
                    << expected.inserted << ',' << expected.duplicate << ',' << expected.removed << ','
                    << expected.absent << ',' << sample.answersChecksum << '\n';
            }
            log << '\t' << speed({row.repeats.begin(), row.repeats.end()});
            all.insert(all.end(), row.repeats.begin(), row.repeats.end());
        }
        log << '\t' << speed(all) << '\n';
    }
    out << csv.str() << std::flush;
    if (!out) {
        throw std::runtime_error("Failed to write CSV");
    }
}

} // namespace lil::bench
