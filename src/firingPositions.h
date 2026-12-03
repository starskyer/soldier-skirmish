#pragma once
#include "attackRange.h"
#include "battleState.h"

namespace skirmish {
constexpr double FiringApproachDistance = 4.5;
void refreshFiringClaims(BattleState &state, const std::vector<Intent> &intents);
RoutePath findFiringApproach(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                             const BattleState &state, const Soldier &unit, EntityRef ref,
                             AttackRange range);
} // namespace skirmish
