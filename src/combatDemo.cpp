#include "combatDemo.h"

namespace skirmish {
Model makeCombatDemo(std::uint32_t seed, bool anyAngle, bool predictCorridors, bool frontlineCombat) {
    std::vector<int> terrain(20 * 12);
    // Opposing archers can shoot across this wall; movement still has to go around it.
    for (int y = 4; y <= 8; ++y)
        terrain[y * 20 + 10] = 1;
    Chessboard board(20, 12, std::move(terrain),
                     {{{Team::Red, {1, 1}, {1, 3}}, {Team::Blue, {18, 10}, {18, 8}}}});
    SimulationOptions options;
    options.seed = seed;
    options.anyAngle = anyAngle;
    options.predictCorridors = predictCorridors;
    options.frontlineCombat = frontlineCombat;
    options.autoSpawn = false;
    Model model(std::move(board), options);
    // The melee hit kills the blue archer while both archers have shots in flight.
    model.deploy(UnitKind::Archer, Team::Red, {6, 5});
    model.deploy(UnitKind::Infantry, Team::Red, {7, 5});
    model.deploy(UnitKind::Archer, Team::Blue, {8, 5}, 15);
    model.deploy(UnitKind::Archer, Team::Red, {9, 8});
    model.deploy(UnitKind::Archer, Team::Blue, {11, 8});
    // Siege shells and the base's faster bolts are visible in the lower right.
    model.deploy(UnitKind::SiegeGun, Team::Red, {15, 10});
    return model;
}
Model makeFiringDemo(std::uint32_t seed, bool anyAngle, bool predictCorridors, bool frontlineCombat) {
    Chessboard board(16, 16, std::vector<int>(16 * 16),
                     {{{Team::Red, {1, 8}, {3, 8}}, {Team::Blue, {13, 8}, {11, 8}}}});
    SimulationOptions options;
    options.seed = seed;
    options.anyAngle = anyAngle;
    options.predictCorridors = predictCorridors;
    options.frontlineCombat = frontlineCombat;
    options.autoSpawn = false;
    options.baseAttacks = false;
    Model model(std::move(board), options);
    for (int x : {6, 5, 4})
        model.deploy(UnitKind::SiegeGun, Team::Red, {x, 8});
    return model;
}
} // namespace skirmish
