#include "combat.h"
#include "movementLab.h"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace skirmish;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
void checkTrial(const Chessboard &board, const SiegeTrial &trial) {
    const auto &s = trial.state;
    check(s.units.size() == (s.tick >= SiegeLab::Reinforcement ? 2u : 1u),
          "Unexpected deployment time");
    for (const auto &[id, unit] : s.units) {
        check(board.walkable(unit.position) && s.occupancy.at(board.index(unit.position)) == id,
              "Invalid reservation");
        if (id == SiegeLab::Archer && trial.yielded)
            check(distanceToBase(unit.worldPosition, s.bases[1]) <= unit.stats.attackRange,
                  "Archer left firing range while yielding");
    }
    if (s.units.size() == 2) {
        const auto &a = s.units.at(SiegeLab::Archer), &b = s.units.at(SiegeLab::Infantry);
        const Point start = a.previousPosition - b.previousPosition;
        const Point relative = (a.worldPosition - b.worldPosition) - start;
        const double length2 = relative.x * relative.x + relative.y * relative.y;
        const double t =
            length2 == 0
                ? 0
                : std::clamp(-(start.x * relative.x + start.y * relative.y) / length2, 0.0, 1.0);
        const auto delta = start + relative * t;
        check(std::hypot(delta.x, delta.y) >= 0.68, "The two paths crossed inside a body");
    }
}
void exercise(bool flank) {
    MovementLab lab(flank ? MovementScene::SiegeFlank : MovementScene::SiegeGate);
    const auto &pair = *lab.siege();
    const auto &a = pair.hold(), &b = pair.yield();
    bool sawDelay = false, usedFlank = false;
    for (Tick t = 1; t <= SiegeLab::Duration; ++t) {
        lab.step();
        check(lab.tick() == t && a.state.tick == b.state.tick, "Timelines differ");
        checkTrial(pair.board(), a);
        checkTrial(pair.board(), b);
        if (flank || !b.yielded) {
            for (const auto &[id, unit] : a.state.units) {
                const auto other = b.state.units.at(id).worldPosition;
                check(unit.worldPosition.x == other.x && unit.worldPosition.y == other.y,
                      "Different motion before an intervention was needed");
            }
            check(a.arrowTicks == b.arrowTicks && a.meleeAttacks == b.meleeAttacks,
                  "Different attack counts on identical timelines");
        }
        if (auto it = a.state.units.find(SiegeLab::Infantry); it != a.state.units.end())
            usedFlank |= it->second.worldPosition.y > 4.5;
        sawDelay |= a.arrowTicks.size() > b.arrowTicks.size();
    }
    if (flank)
        check(usedFlank && !b.yielded && a.firstMeleeRange &&
                  a.firstMeleeRange == b.firstMeleeRange && a.meleeAttacks > 0,
              "A reachable flank should bypass the archer");
    else
        check(!a.firstMeleeRange && a.meleeAttacks == 0 && b.yielded && b.firstMeleeRange &&
                  *b.firstMeleeRange > *b.yielded && b.meleeAttacks > 0 && sawDelay,
              "Only a legal sidestep should open the gate and delay a shot");
    lab.step();
    check(a.arrowTicks.size() == b.arrowTicks.size() &&
              pair.maxShotDelay() ==
                  (flank ? 0 : movementPeriod(SoldierFactory::stats(UnitKind::Archer).moveSpeed)),
          "Final count must distinguish deferred shots from lost shots");
    check(lab.finished() && lab.tick() == SiegeLab::Duration, "Observation window did not end");
    for (const auto *trial : {&a, &b})
        std::cout << (flank ? "flank" : "gate") << (trial == &a ? " hold " : " yield ")
                  << "first_range_tick=" << trial->firstMeleeRange.value_or(0)
                  << " arrows=" << trial->arrowTicks.size() << " melee=" << trial->meleeAttacks
                  << " yield_tick=" << trial->yielded.value_or(0) << '\n';
}
} // namespace
int main() {
    try {
        exercise(false);
        exercise(true);
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
