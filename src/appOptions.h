#pragma once
#include "model.h"
#include <filesystem>

namespace skirmish {
struct AppOptions {
    std::filesystem::path assets, screenshot;
    SimulationOptions simulation;
    Tick ticks = 18000;
    int smokeTicks = 120;
    bool combatDemo = false;
    bool firingDemo = false;
    bool inspect = false;
    bool inspectYield = false;
    Tick inspectTick = 0;
    UnitId inspectUnit = 0;
    bool seedProvided = false;
    bool help = false, check = false, smoke = false, headless = false, requireFinished = false;
};
AppOptions parseOptions(int argc, char **argv, std::filesystem::path defaultAssets);
Model makeAppModel(const AppOptions &options);
// Keep nondeterminism at the interactive application boundary, outside the simulation core.
bool randomizeInteractiveSeed(AppOptions &options);
void printHelp();
int runHeadless(Model &model, Tick limit, bool requireFinished);
} // namespace skirmish
