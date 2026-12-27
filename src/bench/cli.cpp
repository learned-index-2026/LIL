#include "cli.hpp"

#include "help.hpp"

#include <algorithm>
#include <charconv>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>

namespace lil::bench {
namespace {

std::size_t parseNumber(std::string_view option, std::string_view value) {
    std::size_t number{};
    const auto begin = value.data();
    const auto end = begin + value.size();
    const auto [ptr, error] = std::from_chars(begin, end, number);
    if (error != std::errc{} || ptr != end || number == 0) {
        throw std::invalid_argument("Expected a positive integer for " + std::string(option));
    }
    return number;
}

std::string_view optionName(std::string_view option) {
    if (option == "-i") {
        return "--index";
    }
    if (option == "-k") {
        return "--keyset";
    }
    if (option == "-w") {
        return "--workload";
    }
    if (option == "--queries") {
        return "--query";
    }
    return option;
}

std::vector<std::string_view> parseIndexes(std::string_view value) {
    const auto available = availableIndexes();
    std::vector<std::string_view> indexes;
    for (;;) {
        const auto comma = value.find(',');
        const auto name = value.substr(0, comma);
        const auto it = std::find(available.begin(), available.end(), name);
        if (it == available.end()) {
            std::string message = "Unknown index '" + std::string(name) + "'. Available:";
            for (const auto index : available) {
                message += " " + std::string(index);
            }
            throw std::invalid_argument(message);
        }
        if (std::find(indexes.begin(), indexes.end(), name) != indexes.end()) {
            throw std::invalid_argument("Duplicate index: " + std::string(name));
        }
        indexes.push_back(*it);
        if (comma == std::string_view::npos) {
            return indexes;
        }
        value.remove_prefix(comma + 1);
    }
}

DistributionInfo findWorkload(std::string_view name) {
    for (const auto& entry : DISTRIBUTION_NAMES) {
        if (entry.name == name || entry.shortName == name) {
            return entry;
        }
    }
    throw std::invalid_argument("Unknown workload: " + std::string(name));
}

Layout parseLayout(std::string_view value) {
    if (value == "left") {
        return Layout::LEFT;
    }
    if (value == "right") {
        return Layout::RIGHT;
    }
    if (value == "shuffled") {
        return Layout::SHUFFLED;
    }
    throw std::invalid_argument("Expected --layout shuffled, left or right");
}

} // namespace

void printHelp(std::ostream& out) {
    out << HELP_TEXT;
}

Options parseOptions(const std::vector<std::string_view>& args) {
    Options options;
    options.input.dataDir = LIL_DEFAULT_DATA_DIR;
    std::set<std::string_view> seen;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        const auto option = optionName(args[i]);
        if (!seen.insert(option).second) {
            throw std::invalid_argument("Duplicate option: " + std::string(option));
        }
        const auto value = [&] {
            if (i + 1 == args.size() || args[i + 1].empty() || args[i + 1].front() == '-') {
                throw std::invalid_argument("Missing value for " + std::string(option));
            }
            return args[i + 1];
        };
        if (option == "--index") {
            options.indexes = parseIndexes(value());
        } else if (option == "--keyset") {
            options.keyset = findKeyset(value());
        } else if (option == "--workload") {
            options.distribution = findWorkload(value());
        } else if (option == "--layout") {
            options.layout = parseLayout(value());
        } else if (option == "--size") {
            options.input.size = parseNumber(option, value());
        } else if (option == "--query") {
            options.queries = parseNumber(option, value());
        } else {
            throw std::invalid_argument("Unknown option: " + std::string(option));
        }
    }
    if (!seen.count("--size")) {
        options.input.size = options.keyset.uniqueKeys;
    }
    if (options.input.size < 2) {
        throw std::invalid_argument("--size must be at least 2 for a half-filled index");
    }
    if (options.keyset.source == KeySource::SOSD && options.input.size > options.keyset.uniqueKeys) {
        throw std::invalid_argument("Maximum --size for " + std::string(options.keyset.name) + " is " +
                                    std::to_string(options.keyset.uniqueKeys));
    }
    if (options.queries % 10 != 0) {
        throw std::invalid_argument("--query must be a multiple of 10 for 80-10-10");
    }
    if (seen.count("--layout") && options.distribution.type == Distribution::UNIFORM) {
        throw std::invalid_argument("--layout requires zipf or an xy distribution");
    }
    return options;
}

} // namespace lil::bench
