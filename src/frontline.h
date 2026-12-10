#pragma once
#include "battleState.h"
#include <set>

namespace skirmish {
void reconsiderArcherPursuit(const Chessboard &board, const BattleState &state, Soldier &archer, Intent &order);
void coordinateFrontline(const Chessboard &board, BattleState &state,
                         const std::vector<Intent> &orders,
                         const std::map<UnitId, Intent *> &unitOrders, std::set<UnitId> &busy);
} // namespace skirmish
