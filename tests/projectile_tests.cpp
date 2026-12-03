#include "combat.h"
#include "combatDemo.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>

using namespace skirmish;
namespace {
void check(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(message);
}
Chessboard arena() {
    return Chessboard(12, 8, std::vector<int>(96),
                      {{{Team::Red, {1, 1}, {1, 3}}, {Team::Blue, {10, 6}, {10, 4}}}});
}
SimulationOptions quiet() {
    SimulationOptions options;
    options.autoSpawn = false;
    options.baseAttacks = false;
    return options;
}
Projectile arrow(EntityRef target, Point from, std::uint64_t id = 1) {
    return {id,
            {EntityRef::unit(99), target, Team::Red, ProjectileKind::Arrow, from, 15},
            from,
            from,
            0};
}
int chase(bool moving) {
    BattleState state(arena());
    auto target = SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {6, 3});
    state.units.emplace(1, target);
    state.projectiles.push_back(arrow(EntityRef::unit(1), {4, 3}));
    for (int tick = 1; tick <= 100; ++tick) {
        state.tick = tick;
        auto &unit = state.units.at(1);
        unit.previousPosition = unit.worldPosition;
        if (moving)
            unit.worldPosition.x += 3.0 / TicksPerSecond;
        if (!advanceProjectiles(state).empty())
            return tick;
    }
    throw std::runtime_error("Projectile never caught its target");
}
} // namespace
int main() {
    const std::vector<std::pair<const char *, std::function<void()>>> tests = {
        {"ranged damage waits and equal-tick lethal impacts are simultaneous",
         [] {
             Model model(arena(), quiet());
             const auto a = model.deploy(UnitKind::Archer, Team::Red, {4, 3}, 15);
             const auto b = model.deploy(UnitKind::Archer, Team::Blue, {6, 3}, 15);
             model.start();
             model.step();
             check(model.state().units.size() == 2 && model.state().projectiles.size() == 2,
                   "Firing applied damage immediately");
             check(model.state().units.at(a).nextAttack == 61, "Cooldown must start at firing");
             bool died = false;
             for (int i = 0; i < 30; ++i) {
                 model.step();
                 check(model.state().units.size() != 1,
                       "Projectile iteration order caused one-sided death");
                 if (model.state().units.empty()) {
                     died = true;
                     break;
                 }
             }
             check(died && model.state().corpses.count(a) && model.state().corpses.count(b),
                   "Mutual kill did not create two death records");
         }},
        {"same-tick arrows accumulate before the target is removed",
         [] {
             Model model(arena(), quiet());
             model.deploy(UnitKind::Archer, Team::Red, {4, 3});
             model.deploy(UnitKind::Archer, Team::Red, {6, 1});
             const auto victim = model.deploy(UnitKind::Archer, Team::Blue, {6, 3}, 25);
             model.start();
             for (int i = 0; i < 30 && model.state().units.count(victim); ++i)
                 model.step();
             check(model.state().corpses.count(victim) == 1, "Combined arrows were not lethal");
             int impacts = 0;
             for (const auto &hit : model.state().impacts)
                 if (hit.team == Team::Red && !hit.corpse)
                     ++impacts;
             check(impacts == 2, "One equal-tick arrow became a corpse hit due to iteration order");
         }},
        {"dead shooter still hits and incoming arrow strikes the corpse",
         [] {
             Model model(arena(), quiet());
             model.deploy(UnitKind::Archer, Team::Red, {4, 3});
             const auto melee = model.deploy(UnitKind::Infantry, Team::Red, {5, 3});
             const auto victim = model.deploy(UnitKind::Archer, Team::Blue, {6, 3}, 15);
             model.start();
             model.step();
             check(!model.state().units.count(victim) && model.state().corpses.count(victim),
                   "Death record not separated from living registry");
             check(model.state().occupancy[model.board().index({6, 3})] == 0,
                   "Corpse still occupies navigation space");
             check(model.state().projectiles.size() == 2,
                   "A same-tick death cancelled a valid shot");
             bool corpseHit = false;
             for (int i = 0; i < 30; ++i) {
                 model.step();
                 for (const auto &hit : model.state().impacts)
                     corpseHit = corpseHit || hit.corpse;
             }
             check(model.state().units.at(melee).hp == 65, "Dead shooter's arrow lost its damage");
             check(corpseHit && model.state().projectiles.empty(),
                   "Incoming arrow did not finish on corpse");
         }},
        {"moving away delays impact and leaving firing range does not cancel it",
         [] {
             const int stationary = chase(false), moving = chase(true);
             check(stationary >= 17 && stationary <= 19, "Stationary flight time");
             check(moving >= 35 && moving <= 37 && moving > stationary,
                   "Flight time was fixed at firing instead of tracking movement");
         }},
        {"homing changes direction as the target moves",
         [] {
             BattleState state(arena());
             state.units.emplace(1,
                                 SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {7, 3}));
             state.projectiles.push_back(arrow(EntityRef::unit(1), {4, 3}));
             for (int i = 1; i <= 12; ++i) {
                 state.tick = i;
                 auto &unit = state.units.at(1);
                 unit.previousPosition = unit.worldPosition;
                 unit.worldPosition.y += 0.05;
                 check(advanceProjectiles(state).empty(), "Unexpected early hit");
             }
             check(state.projectiles.front().position.y > 3.05,
                   "Projectile retained its original direction");
         }},
        {"relative sweep catches a target crossing between tick endpoints",
         [] {
             BattleState state(arena());
             auto unit = SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {4, 3});
             unit.previousPosition = {4.05, 2};
             unit.worldPosition = {4.05, 4};
             state.units.emplace(1, unit);
             state.projectiles.push_back(arrow(EntityRef::unit(1), {4, 3}));
             state.tick = 1;
             const auto damage = advanceProjectiles(state);
             check(damage.size() == 1 && state.projectiles.empty(),
                   "Moving target tunneled through projectile");
             check(state.units.at(1).hp == 80, "Hit collection mutated HP before batch settlement");
         }},
        {"projectile sweep cannot overshoot a nearby target",
         [] {
             BattleState state(arena());
             state.units.emplace(1,
                                 SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {6, 3}));
             state.projectiles.push_back(arrow(EntityRef::unit(1), {5.79, 3}));
             state.tick = 1;
             check(advanceProjectiles(state).size() == 1, "Projectile overshot contact radius");
             check(state.projectiles.empty(), "Hit projectile was not consumed");
         }},
        {"corpse hit does not redirect damage to a new occupant",
         [] {
             BattleState state(arena());
             state.corpses.emplace(1, Corpse{1, Team::Blue, UnitKind::Archer, {6, 3}, 0, 60});
             state.units.emplace(2,
                                 SoldierFactory::create(2, UnitKind::Infantry, Team::Blue, {6, 3}));
             state.projectiles.push_back(arrow(EntityRef::unit(1), {5.79, 3}));
             state.tick = 1;
             check(advanceProjectiles(state).empty(), "Corpse hit generated live damage");
             check(state.units.at(2).hp == 80 && state.impacts.back().corpse,
                   "A new cell occupant inherited the old target's attack");
         }},
        {"corpse is retained for incoming shots and later reclaimed",
         [] {
             BattleState state(arena());
             state.tick = 500;
             state.corpses.emplace(1, Corpse{1, Team::Blue, UnitKind::Archer, {9, 3}, 0, 1});
             state.projectiles.push_back(arrow(EntityRef::unit(1), {4, 3}));
             pruneCombatEffects(state);
             check(state.corpses.count(1), "Expired corpse removed despite incoming projectile");
             for (int i = 0; i < 100 && !state.projectiles.empty(); ++i) {
                 ++state.tick;
                 advanceProjectiles(state);
                 pruneCombatEffects(state);
             }
             check(state.projectiles.empty() && state.corpses.count(1),
                   "Corpse was absent at impact");
             state.tick += CorpseFadeTicks + 20;
             pruneCombatEffects(state);
             check(state.corpses.empty() && state.impacts.empty(),
                   "Combat remnants leaked after expiry");
         }},
        {"projectile enumeration does not change the set of damage reports",
         [] {
             BattleState first(arena());
             first.units.emplace(1,
                                 SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {6, 3}));
             first.projectiles = {arrow(EntityRef::unit(1), {5.79, 3}, 1),
                                  arrow(EntityRef::unit(1), {6.21, 3}, 2)};
             first.tick = 1;
             auto second = first;
             std::reverse(second.projectiles.begin(), second.projectiles.end());
             const auto a = advanceProjectiles(first), b = advanceProjectiles(second);
             check(a.size() == 2 && b.size() == 2 && a[0].amount + a[1].amount == 30 &&
                       b[0].amount + b[1].amount == 30 && first.units.at(1).hp == 80,
                   "Damage reporting was ordered or applied early");
         }},
        {"walls do not block targeted attacks",
         [] {
             auto board = arena();
             std::vector<int> terrain(board.size());
             terrain[board.index({5, 3})] = 1;
             Model model(Chessboard(12, 8, terrain, board.placements()), quiet());
             const auto a = model.deploy(UnitKind::Archer, Team::Red, {4, 3});
             const auto b = model.deploy(UnitKind::Archer, Team::Blue, {6, 3});
             model.start();
             for (int i = 0; i < 30; ++i)
                 model.step();
             check(model.state().units.at(a).hp == 40 && model.state().units.at(b).hp == 40,
                   "Wall intercepted a projectile");
         }},
        {"death freezes the actual in-transit position between cell centres",
         [] {
             Model model(arena(), quiet());
             const auto mover = model.deploy(UnitKind::SiegeGun, Team::Red, {4, 3}, 15);
             model.deploy(UnitKind::Archer, Team::Blue, {6, 3});
             model.start();
             Cell lastCell{};
             for (int i = 0; i < 45 && model.state().units.count(mover); ++i) {
                 lastCell = model.state().units.at(mover).position;
                 model.step();
             }
             check(model.state().corpses.count(mover), "Moving target was never hit");
             const auto &corpse = model.state().corpses.at(mover);
             check(combatDistance(corpse.position, cellPoint(lastCell)) > 0.05,
                   "Corpse snapped to the grid");
             const Point frozen = corpse.position;
             for (int i = 0; i < 10; ++i)
                 model.step();
             check(combatDistance(model.state().corpses.at(mover).position, frozen) == 0,
                   "Corpse continued moving after death");
         }},
        {"non-target units do not intercept a shot",
         [] {
             BattleState state(arena());
             state.units.emplace(1,
                                 SoldierFactory::create(1, UnitKind::Infantry, Team::Blue, {6, 3}));
             state.units.emplace(2,
                                 SoldierFactory::create(2, UnitKind::Infantry, Team::Blue, {5, 3}));
             state.projectiles.push_back(arrow(EntityRef::unit(1), {4, 3}));
             std::vector<DamageEvent> hits;
             for (int i = 1; i <= 30 && hits.empty(); ++i) {
                 state.tick = i;
                 hits = advanceProjectiles(state);
             }
             check(hits.size() == 1 && hits.front().target == EntityRef::unit(1),
                   "An intervening unit intercepted a targeted shot");
         }},
        {"continuous movement is authoritative and pause freezes all combat state", [] {
             Model model(arena(), quiet());
             const auto unit = model.deploy(UnitKind::SiegeGun, Team::Red, {4, 3});
             model.start();
             model.step();
             model.step();
             const auto &soldier = model.state().units.at(unit);
             const auto offset = soldier.worldPosition - Point{4, 3};
             check(soldier.position == Cell{4, 3} && std::hypot(offset.x, offset.y) > 0 &&
                       std::hypot(offset.x, offset.y) <=
                           2.0 * soldier.stats.moveSpeed / TicksPerSecond + 1e-9,
                   "Moving body must advance by bounded sub-cell steps");
             check(combatDistance(soldier.previousPosition, soldier.worldPosition) > 0,
                   "Continuous position did not advance");
             Model demo = makeCombatDemo();
             demo.start();
             demo.step();
             check(!demo.state().projectiles.empty() && !demo.state().corpses.empty(),
                   "Demo lacks combat state");
             demo.togglePause();
             const auto hash = demo.fingerprint();
             for (int i = 0; i < 100; ++i)
                 check(!demo.step(), "Pause advanced simulation");
             check(hash == demo.fingerprint(), "Pause advanced flight, effects or corpses");
         }}};
    int failures = 0;
    for (const auto &test : tests) {
        try {
            test.second();
            std::cout << "PASS " << test.first << '\n';
        } catch (const std::exception &e) {
            ++failures;
            std::cerr << "FAIL " << test.first << ": " << e.what() << '\n';
        }
    }
    std::cout << tests.size() << " projectile scenarios, " << failures << " failures\n";
    return failures ? 1 : 0;
}
