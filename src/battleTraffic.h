#pragma once
#include "battleState.h"

namespace skirmish {
void coordinateTraffic(const Chessboard &board, BattleState &state, std::vector<Intent> &intents,
                       bool frontline = false);
}
