#pragma once
#include "battleState.h"

namespace skirmish {
struct NarrowLane {
    Point centre, half, axis;
};
std::vector<NarrowLane> findNarrowLanes(const Chessboard &board);
void chooseCorridorRoutes(const Chessboard &board, const std::vector<NarrowLane> &lanes,
                          BattleState &state, std::vector<Intent> &orders);
} // namespace skirmish
