#pragma once

#include "workload.hpp"

#include <array>
#include <cstddef>
#include <string_view>
#include <vector>

namespace lil::bench {

struct DistributionInfo {
    Distribution type;
    std::string_view name;
    std::string_view shortName = name;
};

inline constexpr DistributionInfo DISTRIBUTION_NAMES[]{{Distribution::UNIFORM, "uniform"},
                                                       {Distribution::ZIPF, "zipf"},
                                                       {Distribution::XY_90, "xy_90", "xy90"},
                                                       {Distribution::XY_99, "xy_99", "xy99"},
                                                       {Distribution::XY_9999, "xy_9999", "xy9999"}};

struct Profile {
    Mix mix;
    ReadMode readMode;
};

inline constexpr std::array<Profile, 2> PROFILES{{
        {Mix::READ_ONLY, ReadMode::FIND},
        {Mix::MIXED_80_10_10, ReadMode::LOWER_BOUND},
}};
inline constexpr std::size_t REPEATS = 2;

struct Options {
    KeysetInfo keyset = findKeyset("books64");
    KeysetOptions input;
    std::vector<std::string_view> indexes{"student"};
    DistributionInfo distribution = DISTRIBUTION_NAMES[0];
    Layout layout = Layout::SHUFFLED;
    std::size_t queries = 100'000'000;
};

} // namespace lil::bench
