#include "battleMovement.h"
#include "battleNavigation.h"
#include "firingPositions.h"
#include "combat.h"
#include "discGeometry.h"
#include "pathfinding.h"
#include "steering.h"

namespace skirmish {
std::optional<Cell> gridWaypointInRange(const Chessboard &board, Point origin, AttackRange target) {
    const auto route = gridRoute(
        board, containingCell(origin), [&](Cell p) { return target.contains(cellPoint(p)); },
        [](Cell) { return true; });
    // Skip intermediate grid centres only when the whole circle can take the shortcut.
    for (auto it = route.rbegin(); it != route.rend(); ++it)
        if (clearsTerrain(board, origin, cellPoint(*it), SoldierRadius))
            return *it;
    return std::nullopt;
}

namespace {
Point preferredVelocity(const Chessboard &board, const BattleState &state, Soldier &unit,
                        const Intent &intent) {
    if (!intent.waitingForMove) {
        unit.waypoint.reset();
        return {};
    }
    const auto ref = *intent.target;
    const bool base = ref.kind == EntityKind::Base;
    const Point target =
        base ? cellPoint(state.bases.at(ref.id - 1).center) : state.units.at(ref.id).worldPosition;
    const Cell targetCell = containingCell(target);
    const Point position = unit.worldPosition;
    if (!unit.waypoint || !(unit.target == intent.target) || unit.routeTargetCell != targetCell ||
        combatDistance(position, cellPoint(*unit.waypoint)) < 1e-7 ||
        !clearsTerrain(board, position, cellPoint(*unit.waypoint), SoldierRadius)) {
        unit.waypoint = gridWaypointInRange(board, position,
                                            attackRangeFor(ref, target, unit.stats.attackRange));
        unit.routeTargetCell = targetCell;
    }
    if (!unit.waypoint)
        return {};
    const Point delta = cellPoint(*unit.waypoint) - position;
    const double length = std::hypot(delta.x, delta.y);
    return length > 1e-9 ? delta * std::min<double>(TicksPerSecond, unit.stats.moveSpeed / length)
                         : Point{};
}
} // namespace

bool canDeploy(const Chessboard &board, const BattleState &state, Cell spawn) {
    if (!board.walkable(spawn) ||
        !clearsTerrain(board, cellPoint(spawn), cellPoint(spawn), SoldierRadius))
        return false;
    const Point centre = cellPoint(spawn);
    for (const auto &entry : state.units) {
        const Point offset = entry.second.worldPosition - centre;
        if (dot(offset, offset) < 4 * SoldierRadius * SoldierRadius)
            return false;
    }
    return true;
}

void advanceBattleMovement(const Chessboard &board, BattleState &state,
                           const std::vector<Intent> &intents,
                           const std::vector<MeshTriangle> *mesh) {
    std::vector<SteeringBody> bodies;
    if (mesh)
        refreshFiringClaims(state,intents);
    bodies.reserve(state.units.size());
    for (const auto &action : intents) {
        if (action.actor.kind != EntityKind::Unit)
            continue;
        auto &unit = state.units.at(action.actor.id);
        if (action.trafficAim) {
            const Point delta = *action.trafficAim - unit.worldPosition;
            const double len = std::hypot(delta.x, delta.y);
            unit.preferred =
                len > 0 ? delta * std::min<double>(TicksPerSecond, unit.stats.moveSpeed / len)
                        : Point{};
            unit.nav.status = unit.passage ? "passing" : "yielding";
        } else
            unit.preferred = mesh ? navigateBattle(board, *mesh, state, unit, action)
                                  : preferredVelocity(board, state, unit, action);
        unit.target = action.target;
        bodies.push_back({unit.worldPosition, unit.preferred, unit.velocity, SoldierRadius,
                          static_cast<double>(unit.stats.moveSpeed)});
    }
    const auto velocities = steerBodies(bodies, &board);
    std::size_t i = 0;
    for (const auto &action : intents) {
        if (action.actor.kind != EntityKind::Unit)
            continue;
        auto &unit = state.units.at(action.actor.id);
        unit.previousPosition = unit.worldPosition;
        unit.velocity = velocities[i++];
        const double wanted = dot(unit.preferred, unit.preferred);
        if (mesh && !action.trafficAim && wanted > .01 &&
            dot(unit.velocity, unit.preferred) < .35 * wanted)
            unit.slowTicks = std::min<unsigned>(unit.slowTicks + 1, TicksPerSecond);
        else
            unit.slowTicks = 0;
        if (mesh && !action.trafficAim && wanted > 1e-10) {
            const Point diff = unit.velocity - unit.preferred;
            if (dot(diff, diff) > .25 * .25) {
                unit.nav.avoiding = true;
                unit.nav.stable = 0;
                unit.nav.status =
                    dot(unit.velocity, unit.velocity) < 1e-10 ? "waiting for traffic" : "avoiding";
            } else if (unit.nav.stable < 5)
                ++unit.nav.stable;
        }
        unit.worldPosition = unit.previousPosition + unit.velocity * (1.0 / TicksPerSecond);
        unit.position = containingCell(unit.worldPosition);
    }
}
} // namespace skirmish
