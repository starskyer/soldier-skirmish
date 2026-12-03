#pragma once
#include "simulationTypes.h"

namespace skirmish {
// A circular reach around a unit centre or around the outer cell centres of a square base.
struct AttackRange {
    Point centre;
    double reach;
    double halfExtent = 0;

    Point nearestOnTarget(Point p) const;
    double distanceToTarget(Point p) const;
    bool contains(Point p) const;
    Point nearestInRange(Point p) const;
    std::optional<double> firstEntry(Point from, Point to) const;
};
inline AttackRange attackRangeFor(EntityRef ref, Point centre, int range) {
    return {centre, static_cast<double>(range),
            ref.kind == EntityKind::Base ? double(BaseRadius) : 0.};
}
} // namespace skirmish
