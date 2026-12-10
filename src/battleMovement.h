#pragma once
#include "attackRange.h"
#include "battleState.h"

namespace skirmish {
std::optional<Cell> gridWaypointInRange(const Chessboard &board, Point origin, AttackRange target);
bool canDeploy(const Chessboard &board, const BattleState &state, Cell spawn);
void advanceBattleMovement(const Chessboard &board, BattleState &state,
                           const std::vector<Intent> &intents,
                           const std::vector<MeshTriangle> *mesh = nullptr, bool attackArrival = false);
} // namespace skirmish
