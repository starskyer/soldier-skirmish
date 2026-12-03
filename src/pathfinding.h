#pragma once
#include "battleState.h"
#include <functional>

namespace skirmish {
std::vector<Cell> gridRoute(const Chessboard &board, Cell origin,
                            const std::function<bool(Cell)> &goal,
                            const std::function<bool(Cell)> &passable);
std::optional<Cell> findNextStep(const Chessboard &board, const BattleState &snapshot,
                                 const Soldier &unit, const std::function<bool(Cell)> &goal);
} // namespace skirmish
