#include "benchmark.hpp"
#include "cli.hpp"
#include "report.hpp"

#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    using namespace lil::bench;
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            printHelp(std::cout);
            return 0;
        }
        const auto options = parseOptions({argv + 1, argv + argc});
        printSettings(std::cerr, options);
        const auto result = runBenchmark(options, std::cerr);
        printReport(std::cout, std::cerr, options, result);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[ERROR] " << error.what() << '\n';
        return 1;
    }
}
