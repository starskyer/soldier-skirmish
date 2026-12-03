#include "appOptions.h"
#include <functional>
#include <iostream>
#include <set>
#include <vector>

using namespace skirmish;
namespace {
void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
AppOptions options(std::initializer_list<const char *> arguments) {
    std::vector<std::string> values{"soldier-skirmish"};
    for (auto argument : arguments)
        values.emplace_back(argument);
    std::vector<char *> argv;
    for (auto &value : values)
        argv.push_back(value.data());
    return parseOptions(static_cast<int>(argv.size()), argv.data(), "assets");
}
} // namespace
int main() {
    try {
        std::set<std::uint32_t> generated;
        for (int i = 0; i < 8; ++i) {
            auto startup = options({});
            check(randomizeInteractiveSeed(startup),
                  "Ordinary window startup did not select a fresh seed");
            generated.insert(startup.simulation.seed);
        }
        check(generated.size() > 1, "Independent window startups all reused the same seed");
        for (const auto value : {"0", "1", "42", "4294967295"}) {
            auto fixed = options({"--seed", value});
            const auto seed = fixed.simulation.seed;
            check(fixed.seedProvided && !randomizeInteractiveSeed(fixed) &&
                      fixed.simulation.seed == seed,
                  "An explicit seed, including zero, was randomized");
        }
        for (const auto mode :
             {"--headless", "--smoke-test", "--check-assets", "--help", "--combat-demo"}) {
            auto fixed = options({mode});
            check(!randomizeInteractiveSeed(fixed) && fixed.simulation.seed == 1,
                  "A deterministic execution mode was randomized");
            auto explicitSeed = options({"--seed", "42", mode});
            auto reordered = options({mode, "--seed", "42"});
            check(!randomizeInteractiveSeed(explicitSeed) && !randomizeInteractiveSeed(reordered) &&
                      explicitSeed.simulation.seed == 42 && reordered.simulation.seed == 42,
                  "Mode or argument order overrode the requested seed");
        }
        std::cout << "Interactive launches vary; explicit seeds and deterministic modes remain "
                     "reproducible.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Seed options regression: " << e.what() << '\n';
        return 1;
    }
}
