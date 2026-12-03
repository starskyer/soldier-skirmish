#pragma once
#include "attackRange.h"
#include "battleState.h"
#include <functional>

namespace skirmish {
RoutePath thetaPath(const Chessboard &board, Point start, AttackRange target, double radius,
                    const std::function<bool(Point)> &goalAvailable = {});
RoutePath thetaPointPath(const Chessboard &board, Point start, Point goal, double radius,
                         double maxLength);
Point navigateBattle(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                     const BattleState &state, Soldier &unit, const Intent &intent);
} // namespace skirmish
