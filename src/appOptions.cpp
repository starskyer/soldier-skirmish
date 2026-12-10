#include "appOptions.h"
#include "combatDemo.h"
#include <chrono>
#include <iostream>
#include <limits>

namespace skirmish {
namespace {
std::uint64_t number(const std::string &value, std::uint64_t maximum) {
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("Expected an unsigned integer");
    const auto n = std::stoull(value);
    if (n > maximum)
        throw std::invalid_argument("Numeric argument exceeds limit");
    return n;
}
} // namespace
AppOptions parseOptions(int argc, char **argv, std::filesystem::path assets) {
    AppOptions options;
    options.assets = std::move(assets);
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto value = [&]() {
            if (i + 1 >= argc)
                throw std::invalid_argument("Missing value for " + arg);
            return std::string(argv[++i]);
        };
        if (arg == "--assets")
            options.assets = std::filesystem::u8path(value());
        else if (arg == "--seed") {
            options.simulation.seed = static_cast<std::uint32_t>(
                number(value(), std::numeric_limits<std::uint32_t>::max()));
            options.seedProvided = true;
        } else if (arg == "--nav") {
            const auto mode = value();
            if (mode != "theta" && mode != "theta-frontline" && mode != "theta-corridor" && mode != "theta-static" && mode != "bfs")
                throw std::invalid_argument("Expected --nav theta, theta-frontline, theta-corridor, theta-static or bfs");
            options.simulation.anyAngle = mode != "bfs";
            options.simulation.predictCorridors = mode != "theta-static";
            options.simulation.frontlineCombat = mode != "theta-corridor";
            options.simulation.revisedEngagement = mode != "theta-frontline";
        } else if (arg == "--attack-arrival-after")
            options.simulation.attackArrivalAfter = number(value(), 10000000);
        else if (arg == "--ticks")
            options.ticks = number(value(), 10000000);
        else if (arg == "--smoke-ticks")
            options.smokeTicks = static_cast<int>(number(value(), 18000));
        else if (arg == "--inspect-at") {
            options.inspectTick = number(value(), 10000000);
            options.inspectUnit = number(value(), std::numeric_limits<UnitId>::max());
            if (!options.inspectUnit)
                throw std::invalid_argument("Unit IDs start at 1");
            options.inspect = true;
        } else if (arg == "--inspect-yield") {
            options.inspect = true;
            options.inspectYield = true;
        } else if (arg == "--inspect")
            options.inspect = true;
        else if (arg == "--combat-demo")
            options.combatDemo = true;
        else if (arg == "--firing-demo") {
            options.firingDemo = true;
            options.inspect = true;
        } else if (arg == "--screenshot")
            options.screenshot = std::filesystem::u8path(value());
        else if (arg == "--check-assets")
            options.check = true;
        else if (arg == "--smoke-test")
            options.smoke = true;
        else if (arg == "--headless")
            options.headless = true;
        else if (arg == "--require-finished")
            options.requireFinished = true;
        else if (arg == "--help")
            options.help = true;
        else
            throw std::invalid_argument("Unknown argument: " + arg);
    }
    if (static_cast<int>(options.check) + options.smoke + options.headless > 1)
        throw std::invalid_argument("Choose one execution mode");
    if (options.combatDemo && options.firingDemo)
        throw std::invalid_argument("Choose one demo scenario");
    if (options.inspectUnit && options.inspectYield)
        throw std::invalid_argument("Choose one replay starting point");
    if (!options.screenshot.empty() && !options.smoke)
        throw std::invalid_argument("Screenshots require --smoke-test");
    return options;
}
Model makeAppModel(const AppOptions &options) {
    if (options.firingDemo || options.combatDemo) {
        const auto scenario = options.firingDemo ? makeFiringDemo : makeCombatDemo;
        auto model = scenario(options.simulation.seed, options.simulation.anyAngle,
                              options.simulation.predictCorridors, options.simulation.frontlineCombat);
        model.setRevisedEngagement(options.simulation.revisedEngagement);
        if (options.simulation.attackArrivalAfter)
            model.setAttackArrivalAfter(*options.simulation.attackArrivalAfter);
        return model;
    }
    return Model(Chessboard::load(options.assets / "map.txt", options.assets / "base.txt"),
                 options.simulation);
}
bool randomizeInteractiveSeed(AppOptions &options) {
    if (options.seedProvided || options.headless || options.smoke || options.check ||
        options.help || options.combatDemo || options.firingDemo)
        return false;
    std::random_device entropy;
    const auto time = static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    // Include startup time as well, for standard libraries whose random_device is deterministic.
    std::seed_seq mix{static_cast<std::uint32_t>(entropy()), static_cast<std::uint32_t>(entropy()),
                      static_cast<std::uint32_t>(time), static_cast<std::uint32_t>(time >> 32)};
    mix.generate(&options.simulation.seed, &options.simulation.seed + 1);
    return true;
}
void printHelp() {
    std::cout
        << "soldier-skirmish [--assets DIR] [--seed N] [--check-assets | --smoke-test | "
           "--headless]\n"
        << "  --ticks N --require-finished   bounded headless simulation\n"
        << "  --nav theta|theta-frontline|theta-corridor|theta-static|bfs    theta is the current battle AI\n"
        << "  --inspect                     show navigation and follow a soldier at startup\n"
        << "  --inspect-at TICK ID          seek to a replay tick, select a unit and pause\n"
        << "  --attack-arrival-after TICK   override activation tick for predicting attack stops\n"
        << "  --inspect-yield               pause at the first friendly yield in a replay\n"
        << "  --seed N                      replay a seed (interactive default: random)\n"
        << "  --screenshot FILE.png         save the smoke-test frame\n"
        << "  --smoke-ticks N               render after N smoke-test ticks (default 120)\n"
        << "  --combat-demo                small projectile/corpse demonstration\n"
        << "  --firing-demo                three siege guns approaching the same base\n"
        << "Headless, smoke tests and combat demo default to seed 1.\n"
        << "soldier-skirmish-sim uses headless simulation without SDL.\n";
}
int runHeadless(Model &model, Tick limit, bool requireFinished) {
    model.start();
    for (Tick i = 0; i < limit && !finished(model.state().status); ++i)
        model.step();
    const auto &state = model.state();
    std::cout << "status=" << statusName(state.status) << " seed=" << model.seed()
              << " tick=" << state.tick << " units=" << state.units.size()
              << " red_hp=" << state.bases[0].hp << " blue_hp=" << state.bases[1].hp
              << " fingerprint=" << model.fingerprint() << '\n';
    return requireFinished && !finished(state.status) ? 2 : 0;
}
} // namespace skirmish
