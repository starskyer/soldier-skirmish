#include "rejoinLab.h"
#include "discGeometry.h"
#include "soldier.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
namespace {
constexpr double Dt = 1.0 / TicksPerSecond;
constexpr Tick HoldTime = 120;
constexpr Point Stop{5.94, 6.81}, Exit{8.85, 5.95};
double length(Point v) {
    return std::hypot(v.x, v.y);
}
Point towards(Point from, Point to, double speed) {
    const Point delta = to - from;
    const double d = length(delta);
    return d < 1e-10 ? Point{} : delta * std::min(1 / Dt, speed / d);
}
double pathDistance(const RoutePath &path, Point p) {
    double nearest = dot(p - path.points.front(), p - path.points.front());
    for (std::size_t i = 1; i < path.points.size(); ++i)
        nearest = std::min(nearest, pointSegment2(p, path.points[i - 1], path.points[i]));
    return std::sqrt(nearest);
}
// Project onto the next section of the reference. A series of short arc samples
// can be passed during a sidestep; the next turn must still be visible to a disc.
Point nextTarget(const Chessboard &board, const RoutePath &route, Point p, double radius,
                 std::size_t &next) {
    double best = 1e30, scanned = 0;
    Point foot = route.points[next - 1];
    for (std::size_t i = next; i < route.points.size() && scanned < 2.0; ++i) {
        const Point a = route.points[i - 1], b = route.points[i], ab = b - a;
        const double t = std::clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
        const Point proj = a + ab * t;
        const double d = length(p - proj);
        if (d <= best + 1e-9) {
            best = d;
            foot = proj;
            next = i;
        }
        scanned += length(b - proj);
    }
    Point aim = route.points[next], from = foot;
    double ahead = 1.4;
    for (std::size_t i = next; i < route.points.size() && ahead > 1e-8; ++i) {
        const Point end = route.points[i];
        const double d = length(end - from);
        const Point target = d > ahead ? interpolate(from, end, ahead / d) : end;
        if (!clearsTerrain(board, p, target, radius))
            break;
        aim = target;
        ahead -= d;
        from = end;
    }
    return aim;
}
} // namespace
RejoinLab::RejoinLab(const RoutePath &reference, double radius)
    : soldier{reference.points.at(0),
              {},
              {},
              radius,
              double(SoldierFactory::stats(UnitKind::Infantry).moveSpeed)},
      ally{{6.7, 7.7}, {}, {}, 0.46, 1.8}, trail{soldier.position}, allyTrail{ally.position} {
    record(RejoinEvent::Start);
}
void RejoinLab::record(RejoinEvent e) {
    marks.push_back({e, tick, soldier.position});
}
void RejoinLab::step(const Chessboard &board, const FunnelChannel &channel,
                     const RoutePath &reference) {
    if (arrived)
        return;
    ++tick;
    const bool leaving = allyPhase == AllyPhase::Hold && tick - heldFrom >= HoldTime;
    if (leaving) {
        allyPhase = AllyPhase::Leave;
        ally.maxSpeed = 2.8;
    }
    ally.preferred =
        allyPhase == AllyPhase::Hold
            ? Point{}
            : towards(ally.position, allyPhase == AllyPhase::Approach ? Stop : Exit, ally.maxSpeed);
    const auto &route = repaired.points.empty() ? reference : repaired;
    soldier.preferred =
        towards(soldier.position, nextTarget(board, route, soldier.position, soldier.radius, next),
                soldier.maxSpeed);
    const auto v = steerBodies({soldier, ally}, &board);
    const Point from = soldier.position;
    soldier.velocity = v[0];
    ally.velocity = v[1];
    soldier.position = from + v[0] * Dt;
    ally.position = ally.position + v[1] * Dt;
    trail.push_back(soldier.position);
    allyTrail.push_back(ally.position);
    if (leaving)
        record(RejoinEvent::AllyLeaving);
    if (allyPhase == AllyPhase::Approach && length(ally.position - Stop) < 1e-7) {
        heldFrom = tick;
        allyPhase = AllyPhase::Hold;
        record(RejoinEvent::AllyStopped);
    }
    if (length(soldier.position - from) > 1e-10) {
        RoutePath leg;
        leg.append(from, false);
        leg.append(soldier.position, false);
        const auto visit = traceTriangles(channel.mesh, leg);
        const auto &seq = channel.guide.triangles;
        const auto found = std::find(seq.begin(), seq.end(), visit.triangles.back());
        gate = static_cast<std::size_t>(found - seq.begin());
    }
    offset = pathDistance(reference, soldier.position);
    if (maxOffset < soldier.radius && offset >= soldier.radius)
        record(RejoinEvent::Wide);
    maxOffset = std::max(maxOffset, offset);
    const bool adjusted = length(v[0] - soldier.preferred) > 0.25;
    adjustedTicks = adjusted ? adjustedTicks + 1 : 0;
    clearTicks = adjusted ? 0 : clearTicks + 1;
    if (!encounter && adjustedTicks == 5) {
        encounter = true;
        record(RejoinEvent::Avoiding);
    }
    // After an actual encounter, reconnect only when the two bodies have opened
    // a safe gap and are separating. Keep the same goal and remaining portals.
    const Point gap = soldier.position - ally.position;
    if (encounter && clearTicks >= 5 && length(gap) > soldier.radius + ally.radius + 0.12 &&
        dot(gap, v[0] - v[1]) > 0 && gate < channel.guide.triangles.size()) {
        if ((repaired.points.empty() ? offset : pathDistance(route, soldier.position)) > 0.18) {
            auto candidate = runRadiusFunnel(board, channel, soldier.position,
                                             reference.points.back(), soldier.radius, gate);
            if (!candidate.points.empty()) {
                auto actual = traceTriangles(channel.mesh, candidate);
                const auto &seq = channel.guide.triangles;
                if (std::equal(actual.triangles.begin(), actual.triangles.end(), seq.begin() + gate,
                               seq.end())) {
                    repaired = std::move(candidate);
                    next = 1;
                    repairGate = gate;
                    encounter = false;
                    record(RejoinEvent::NewRoute);
                }
            }
        } else {
            encounter = false;
            record(RejoinEvent::Resumed);
        }
    }
    if (length(soldier.position - reference.points.back()) < 1e-7) {
        arrived = true;
        record(RejoinEvent::Arrived);
    }
}
} // namespace skirmish
