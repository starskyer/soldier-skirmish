#pragma once
#include "attackRange.h"
#include "battleState.h"

namespace skirmish {
double combatDistance(Point a, Point b);
double distanceToBase(Point point, const Base &base);
constexpr double ProjectileUnitHitRadius = 0.2;
double projectileSpeed(ProjectileKind kind);
std::optional<Point> entityPosition(const BattleState &state, EntityRef entity);
// Only projectile/effect state changes here. HP and the living unit registry stay immutable.
std::vector<DamageEvent> advanceProjectiles(BattleState &state);
void pruneCombatEffects(BattleState &state);
} // namespace skirmish
