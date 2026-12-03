#include "vision.h"
#include "combat.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
bool teamSeesPoint(const BattleState &state, Team team, Point point) {
    const auto &base = state.bases[teamIndex(team)];
    if (base.hp > 0 && combatDistance(cellPoint(base.center), point) <= base.range + 1e-9)
        return true;
    return std::any_of(state.units.begin(), state.units.end(), [&](const auto &entry) {
        const auto &observer = entry.second;
        return observer.team == team && observer.hp > 0 &&
               combatDistance(observer.worldPosition, point) <= observer.stats.visionRange + 1e-9;
    });
}

Vision::Vision(const Chessboard &board) : columns_(board.columns()), size_(board.size()) {}
void Vision::refresh(const BattleState &state) {
    for (auto &sources : views_)
        sources.clear();
    const auto add = [&](Team team, VisionCircle source) {
        views_[0].push_back(source);
        views_[teamIndex(team) + 1].push_back(source);
    };
    for (const auto &base : state.bases)
        if (base.hp > 0) {
            const auto p = cellPoint(base.center);
            add(base.team, {p, p, base.range});
        }
    for (const auto &entry : state.units) {
        const auto &unit = entry.second;
        if (unit.hp > 0)
            add(unit.team, {unit.previousPosition, unit.worldPosition, unit.stats.visionRange});
    }
}
const std::vector<VisionCircle> &Vision::circlesForView(int mode) const {
    if (mode < 0 || mode > 2)
        throw std::invalid_argument("Invalid vision mode");
    return views_[mode];
}
bool Vision::visible(int mode, Point point) const {
    const auto &sources = circlesForView(mode);
    return std::any_of(sources.begin(), sources.end(), [&](const VisionCircle &source) {
        return combatDistance(source.centre, point) <= source.radius + 1e-9;
    });
}
bool Vision::visible(int mode, int cell) const {
    if (cell < 0 || cell >= size_)
        throw std::out_of_range("Cell outside battlefield");
    return visible(mode, cellPoint({cell % columns_, cell / columns_}));
}
} // namespace skirmish
