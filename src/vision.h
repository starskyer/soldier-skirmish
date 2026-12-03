#pragma once
#include "battleState.h"

namespace skirmish {
bool teamSeesPoint(const BattleState &state, Team team, Point point);

struct VisionCircle {
    Point previous, centre;
    int radius;
};

class Vision {
  public:
    explicit Vision(const Chessboard &board);
    void refresh(const BattleState &state);
    bool visible(int mode, int cell) const;
    bool visible(int mode, Point point) const;
    const std::vector<VisionCircle> &circlesForView(int mode) const;

  private:
    int columns_, size_;
    std::array<std::vector<VisionCircle>, 3> views_; // Combined, red, blue.
};
} // namespace skirmish
