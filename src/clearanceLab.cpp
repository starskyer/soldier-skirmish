#include "clearanceLab.h"
#include "discGeometry.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
namespace {
Point advanceToward(Point start, Point goal, double speed) {
    const Point delta = goal - start;
    const double length = std::hypot(delta.x, delta.y);
    const double step = speed / TicksPerSecond;
    return length <= step ? goal : start + delta * (step / length);
}

bool at(Point a, Point b) {
    return a.x == b.x && a.y == b.y;
}

bool clearsArcher(Point from, Point to, Point oldBow, Point newBow) {
    constexpr double diameter = 2 * Passage::Radius;
    return pointSegment2({}, from - oldBow, to - newBow) >= diameter * diameter;
}

// For this straight corridor the neck is at the archer's x. Try a line midway through the gap,
// with short approach/exit segments. Every leg is checked against the actual walls and body.
bool throughRoute(PassageTrial &trial) {
    const auto &p = trial.passage;
    if (p.opening(trial.archer) <= 2 * Passage::Radius)
        return false;
    const double y = (trial.archer.y + Passage::Radius + Passage::Width) / 2;
    constexpr double side = 2 * Passage::Radius + 0.05;
    const std::array<Point, 3> path{Point{Passage::ArcherX - side, y},
                                    Point{Passage::ArcherX + side, y}, Passage::Exit};
    Point previous = trial.infantry;
    for (Point next : path) {
        if (!p.clearsWalls(previous, next, Passage::Radius) ||
            !clearsArcher(previous, next, trial.archer, trial.archer))
            return false;
        previous = next;
    }
    trial.route = path;
    return true;
}
} // namespace

double Passage::topAt(double x, double r) const {
    if (x < LeftLip || x > RightLip)
        return r;
    const double side = std::min(x - LeftLip, RightLip - x);
    if (side >= r)
        return r - depth;
    // Inflating each inside corner produces a quarter circle.
    return std::max(r - depth, std::sqrt(std::max(0.0, r * r - side * side)));
}

bool Passage::clearsWalls(Point from, Point to, double r) const {
    const auto inside = [&](Point p) {
        return p.x >= 0 && p.x <= Length && p.y >= topAt(p.x, 0) && p.y <= Width;
    };
    if (!inside(from) || !inside(to))
        return false;
    const std::array<Point, 8> boundary{
        Point{0, 0},        Point{LeftLip, 0}, Point{LeftLip, -depth}, Point{RightLip, -depth},
        Point{RightLip, 0}, Point{Length, 0},  Point{Length, Width},   Point{0, Width}};
    for (std::size_t i = 0; i < boundary.size(); ++i)
        if (segmentDistance2(from, to, boundary[i], boundary[(i + 1) % boundary.size()]) < r * r)
            return false;
    return true;
}

PassageTrial::PassageTrial(double depth) : passage{depth} {}
bool PassageTrial::finished() const {
    return phase == PassagePhase::Blocked || phase == PassagePhase::Arrived;
}

void PassageTrial::step() {
    previousArcher = archer;
    previousInfantry = infantry;
    if (finished())
        return;
    constexpr double walkSpeed = 0.95, yieldSpeed = 0.33;
    constexpr Point waitPoint{Passage::ArcherX - 2 * Passage::Radius - 0.16, 0.5};
    // Let both archers demonstrate the fullest sidestep, including the unsuccessful one.
    const Point parked{Passage::ArcherX, -passage.depth + Passage::Radius + 0.02};
    if (phase != PassagePhase::Approach) {
        const Point next = advanceToward(archer, parked, yieldSpeed);
        if (passage.clearsWalls(archer, next, Passage::Radius) &&
            clearsArcher(infantry, infantry, archer, next))
            archer = next;
        if (phase == PassagePhase::Yield) {
            if (throughRoute(*this))
                phase = PassagePhase::Pass;
            else if (at(archer, parked))
                phase = PassagePhase::Blocked;
        }
    }
    if (phase != PassagePhase::Pass && phase != PassagePhase::Approach)
        return;
    const Point target = phase == PassagePhase::Approach ? waitPoint : route[nextWaypoint];
    const Point next = advanceToward(infantry, target, walkSpeed);
    if (passage.clearsWalls(infantry, next, Passage::Radius) &&
        clearsArcher(infantry, next, previousArcher, archer))
        infantry = next;
    if (!at(infantry, target))
        return;
    if (phase == PassagePhase::Approach)
        phase = PassagePhase::Yield;
    else if (++nextWaypoint == route.size())
        phase = PassagePhase::Arrived;
}

void ClearanceLab::step() {
    shallow.step();
    deep.step();
}
} // namespace skirmish
