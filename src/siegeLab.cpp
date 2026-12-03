#include "siegeLab.h"
#include "attackBehavior.h"
#include "combat.h"
#include "pathfinding.h"
#include "turnResolver.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace skirmish {
namespace {
Chessboard makeBoard(bool openFlank) {
    // Target base is the 3x3 footprint on the right. One tile connects the lower bypass.
    constexpr std::array<std::string_view, 7> map{"#############", "#############", "...####.#...#",
                                                  "............#", "...##.##....#", "#####....####",
                                                  "#############"};
    std::vector<int> terrain;
    for (auto row : map)
        for (char tile : row)
            terrain.push_back(tile == '#');
    const int width = static_cast<int>(map.front().size());
    terrain[5 * width + 6] = !openFlank;
    return Chessboard(width, static_cast<int>(map.size()), std::move(terrain),
                      {{{Team::Red, {1, 3}, {3, 3}}, {Team::Blue, {10, 3}, {8, 3}}}});
}
void deploy(const Chessboard &board, BattleState &state, UnitId id, UnitKind kind, Cell cell) {
    if (!board.walkable(cell) || state.occupancy.at(board.index(cell)) != 0)
        throw std::logic_error("Blocked experimental deployment");
    state.units.emplace(id, SoldierFactory::create(id, kind, Team::Red, cell));
    state.occupancy[board.index(cell)] = id;
}

// Test the route with the proposed parking cell occupied. A free tile alone is insufficient.
std::optional<Cell> findYieldCell(const Chessboard &board, const BattleState &state,
                                  const Soldier &archer, const Soldier &infantry) {
    for (Cell side : board.neighbors(archer.position)) {
        if (!board.walkable(side) || state.occupancy[board.index(side)] ||
            board.distanceToBase(side, Team::Blue) > archer.stats.attackRange)
            continue;
        auto preview = state;
        preview.occupancy[board.index(archer.position)] = 0;
        preview.occupancy[board.index(side)] = archer.id;
        if (findNextStep(board, preview, infantry, [&](Cell p) {
                return board.distanceToBase(p, Team::Blue) <= infantry.stats.attackRange;
            }))
            return side;
    }
    return std::nullopt;
}
} // namespace

SiegeTrial::SiegeTrial(const Chessboard &board) : state(board) {
    deploy(board, state, SiegeLab::Archer, UnitKind::Archer, {4, 3});
}
SiegeLab::SiegeLab(bool openFlank) : board_(makeBoard(openFlank)), hold_(board_), yield_(board_) {}

void SiegeLab::advance(SiegeTrial &trial, bool allowYield) {
    auto &s = trial.state;
    ++s.tick;
    if (s.tick == Reinforcement)
        deploy(board_, s, Infantry, UnitKind::Infantry, {6, 3});
    for (auto &entry : s.units) {
        auto &unit = entry.second;
        unit.previousPosition = unit.worldPosition;
        unit.worldPosition = motionPosition(unit, s.tick);
    }
    const auto &archer = s.units.at(Archer);
    std::vector<Intent> intents{AttackBehavior::planUnit(board_, s, archer)};
    trial.blocked = false;
    if (const auto it = s.units.find(Infantry); it != s.units.end()) {
        const auto &infantry = it->second;
        const auto plan = AttackBehavior::planUnit(board_, s, infantry);
        intents.push_back(plan);
        if (!trial.firstMeleeRange &&
            distanceToBase(infantry.worldPosition, s.bases[1]) <= infantry.stats.attackRange + 1e-9)
            trial.firstMeleeRange = s.tick;
        trial.blocked = plan.waitingForMove && plan.kind == ActionKind::Wait;
        if (allowYield && trial.blocked && s.tick >= archer.nextMove &&
            squareDistance(archer.position, infantry.position) == 1 &&
            distanceToBase(archer.worldPosition, s.bases[1]) <= archer.stats.attackRange) {
            if (auto side = findYieldCell(board_, s, archer, infantry)) {
                intents.front().kind = ActionKind::Move;
                intents.front().destination = *side;
            }
        }
    }
    const auto resolved = resolveTurn(board_, s, intents, trial.conflicts, trial.draws);
    // The target is a firing dummy. Count legal launches/strikes at a matched observation time.
    for (auto actor : resolved.attacks) {
        auto &unit = s.units.at(actor.id);
        unit.nextAttack = s.tick + TicksPerSecond;
        unit.nextMove = std::max(unit.nextMove, unit.nextAttack);
        if (unit.kind == UnitKind::Archer) {
            trial.arrowTicks.push_back(s.tick);
        } else {
            ++trial.meleeAttacks;
            trial.lastMelee = s.tick;
        }
    }
    for (const auto &move : resolved.moves) {
        auto &unit = s.units.at(move.unit);
        if (unit.id == Archer && allowYield && trial.blocked)
            trial.yielded = s.tick;
        s.occupancy[board_.index(move.from)] = 0;
        s.occupancy[board_.index(move.to)] = unit.id;
        const Tick arrival = s.tick + movementPeriod(unit.stats.moveSpeed);
        unit.motion = {move.from, move.to, s.tick, arrival};
        unit.position = move.to;
        unit.nextMove = arrival;
        unit.nextAttack = std::max(unit.nextAttack, arrival);
    }
}
void SiegeLab::step() {
    if (tick() >= Duration)
        return;
    advance(hold_, false);
    advance(yield_, true);
}
Tick SiegeLab::maxShotDelay() const {
    Tick longest = 0;
    const auto count = std::min(hold_.arrowTicks.size(), yield_.arrowTicks.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (yield_.arrowTicks[i] > hold_.arrowTicks[i])
            longest = std::max(longest, yield_.arrowTicks[i] - hold_.arrowTicks[i]);
    }
    return longest;
}
} // namespace skirmish
