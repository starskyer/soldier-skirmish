#include "attackBehavior.h"
#include "combat.h"
#include "pathfinding.h"
#include "vision.h"
#include <limits>

namespace skirmish {
namespace {
constexpr double SharedPursuitExtraRange = 1.0;

const Soldier *nearestEnemy(const BattleState &state, const Soldier &actor, int range) {
    const Soldier *selected = nullptr;
    double best = std::numeric_limits<double>::max();
    for (const auto &entry : state.units) {
        const auto &other = entry.second;
        if (other.hp <= 0 || other.team == actor.team)
            continue;
        const double distance = combatDistance(actor.worldPosition, other.worldPosition);
        if (distance <= range + 1e-9 && distance < best) {
            selected = &other;
            best = distance;
        }
    }
    return selected;
}
const Soldier *currentEnemy(const BattleState &state, const Soldier &actor) {
    if (!actor.target || actor.target->kind != EntityKind::Unit)
        return nullptr;
    const auto found = state.units.find(actor.target->id);
    if (found == state.units.end() || found->second.team == actor.team || found->second.hp <= 0)
        return nullptr;
    return &found->second;
}

const Soldier *selectEnemy(const BattleState &state, const Soldier &actor) {
    if (actor.stats.unitDamage <= 0)
        return nullptr;
    const auto *current = currentEnemy(state, actor);
    if (!current)
        return nearestEnemy(state, actor, actor.stats.visionRange);
    const double distance = combatDistance(actor.worldPosition, current->worldPosition);
    if (distance <= actor.stats.attackRange + 1e-9)
        return current;
    const bool flanking = actor.frontline && actor.frontline->choice == FrontlineChoice::Flank &&
                          actor.frontline->enemy == current->id;
    if (distance > actor.stats.visionRange + 1e-9 &&
        ((!flanking && distance > actor.stats.visionRange + SharedPursuitExtraRange + 1e-9) ||
         !teamSeesPoint(state, actor.team, current->worldPosition)))
        return nearestEnemy(state, actor, actor.stats.visionRange);
    if (state.tick >= actor.nextAttack) {
        if (const auto *opportunity = nearestEnemy(state, actor, actor.stats.attackRange))
            return opportunity;
    }
    return current;
}
} // namespace
Intent AttackBehavior::combatIntent(const BattleState &state, const Soldier &unit) {
    Intent action{EntityRef::unit(unit.id),
                  ActionKind::Wait,
                  unit.position,
                  unit.position,
                  std::nullopt,
                  false};
    const auto *target = selectEnemy(state, unit);
    const Team enemy = opponent(unit.team);
    action.target = target ? EntityRef::unit(target->id) : EntityRef::base(enemy);
    const double distance = target ? combatDistance(unit.worldPosition, target->worldPosition)
                                   : distanceToBase(unit.worldPosition, state.bases[teamIndex(enemy)]);
    if (distance <= unit.stats.attackRange + 1e-9) {
        if (state.tick >= unit.nextAttack)
            action.kind = ActionKind::Attack;
        return action;
    }
    action.waitingForMove = state.tick >= unit.nextMove;
    return action;
}

// Grid comparison scenes still reserve whole cells and demonstrate deliberate yielding.
Intent AttackBehavior::planUnit(const Chessboard &board, const BattleState &state,
                                const Soldier &unit) {
    auto action = combatIntent(state, unit);
    if (!action.waitingForMove)
        return action;
    const auto *target =
        action.target->kind == EntityKind::Unit ? &state.units.at(action.target->id) : nullptr;
    const Team enemy = opponent(unit.team);
    const auto next = findNextStep(board, state, unit, [&](Cell p) {
        return target ? combatDistance(cellPoint(p), target->worldPosition) <=
                            unit.stats.attackRange + 1e-9
                      : board.distanceToBase(p, enemy) <= unit.stats.attackRange;
    });
    if (next) {
        action.kind = ActionKind::Move;
        action.destination = *next;
    }
    return action;
}
Intent AttackBehavior::planBase(const BattleState &state, const Base &base) {
    Intent action{EntityRef::base(base.team),
                  ActionKind::Wait,
                  base.center,
                  base.center,
                  std::nullopt,
                  false};
    if (base.hp <= 0)
        return action;
    double best = std::numeric_limits<double>::max();
    for (const auto &entry : state.units) {
        const auto &unit = entry.second;
        const double distance = combatDistance(cellPoint(base.center), unit.worldPosition);
        if (unit.hp > 0 && unit.team != base.team && distance <= base.range + 1e-9 &&
            distance < best) {
            best = distance;
            action.target = EntityRef::unit(unit.id);
            action.kind = state.tick >= base.nextAttack ? ActionKind::Attack : ActionKind::Wait;
        }
    }
    return action;
}
} // namespace skirmish
