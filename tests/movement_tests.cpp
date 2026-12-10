#include "battleMovement.h"
#include "discGeometry.h"
#include "movementLab.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

using namespace skirmish;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
double length(Point p) {
    return std::hypot(p.x, p.y);
}
void checkParkingPrediction() {
    // The walker needs 0.053 s to arrive. The crossing traffic reaches its parked body later.
    const SteeringBody attacker{{0, 0}, {3, 0}, {}, SoldierRadius, 3, AttackRange{{1.16, 0}, 1}};
    SteeringBody crossing{{.82, -1}, {0, 2}, {0, 2}, SoldierRadius, 3};
    check(length(steerBodies({attacker, crossing}).front()) < 1e-8,
          "Drove into a slot that would be occupied after arrival");
    crossing.position.y = .9;
    check(steerBodies({attacker, crossing}).front().x > 2.99,
          "Kept waiting after crossing traffic had cleared");
}
void exercise(MovementScene scene) {
    MovementLab lab(scene);
    const auto initial = lab.walkers();
    bool adjusted = false;
    double minGap = std::numeric_limits<double>::max();
    while (!lab.finished() && lab.tick() < 1800) {
        lab.step();
        const auto &walkers = lab.walkers();
        for (size_t i = 0; i < walkers.size(); ++i) {
            const auto &a = walkers[i];
            const Point goalOffset = a.goal - a.previous;
            check(std::abs(goalOffset.x * a.preferred.y - goalOffset.y * a.preferred.x) < 1e-9 &&
                      goalOffset.x * a.preferred.x + goalOffset.y * a.preferred.y >= 0,
                  "Preferred arrow did not point to the stop point");
            check(length((a.position - a.previous) * TicksPerSecond - a.velocity) < 1e-10,
                  "Actual arrow differs from the applied displacement");
            check(length(a.velocity) <= a.maxSpeed + 1e-10, "Walker exceeded its speed limit");
            check(a.position.x >= a.radius && a.position.x <= 26 - a.radius &&
                      a.position.y >= a.radius && a.position.y <= 10 - a.radius,
                  "Walker left view");
            if (initial[i].maxSpeed == 0)
                check(length(a.position - initial[i].position) == 0, "Stationary unit moved");
            adjusted |= length(a.velocity - a.preferred) > 0.25;
            for (size_t j = 0; j < i; ++j) {
                const auto &b = walkers[j];
                const Point from = a.previous - b.previous;
                const Point sweep = (a.position - b.position) - from;
                const double square = sweep.x * sweep.x + sweep.y * sweep.y;
                const double t =
                    square == 0
                        ? 0
                        : std::clamp(-(from.x * sweep.x + from.y * sweep.y) / square, 0.0, 1.0);
                minGap = std::min(minGap, length(from + sweep * t) - a.radius - b.radius);
                check(minGap >= -1e-10, "Body overlap during the tick");
            }
        }
    }
    std::cout << "scene=" << static_cast<int>(scene) << " tick=" << lab.tick()
              << " minimum edge gap=" << minGap << " adjusted=" << adjusted << '\n';
    check(lab.finished(), "Scenario stalled before everyone reached their destination");
    check(adjusted, "Scenario never exercised avoidance");
}
void checkFunnelChannel(const RouteLab &lab) {
    const auto &c = *lab.channel;
    const auto &guide = lab.left.plan;
    const auto &route = lab.right.plan;
    check(c.mesh.size() == 10 && c.guide.triangles.size() == 8 &&
              c.guide.portals.size() + 1 == c.guide.triangles.size(),
          "Unexpected slalom mesh or corridor");
    check(traceChannel(lab.board, route).guide.triangles == c.guide.triangles,
          "Funnel left the guide corridor");
    double previous = -1;
    for (std::size_t i = 0; i < c.guide.portals.size(); ++i) {
        const auto &e = c.guide.portals[i];
        for (auto id : {c.guide.triangles[i], c.guide.triangles[i + 1]}) {
            const auto &t = c.mesh[id];
            for (auto p : {e.left, e.right})
                check(
                    std::any_of(t.begin(), t.end(), [&](Point v) { return length(v - p) < 1e-9; }),
                    "Portal missing from adjacent triangle");
        }
        check(pointSegment2(e.crossing, e.left, e.right) < 1e-15, "Crossing outside portal");
        double distance = 0;
        bool crossed = false;
        for (std::size_t j = 1; j < guide.points.size(); ++j) {
            const auto a = guide.points[j - 1], b = guide.points[j];
            if (pointSegment2(e.crossing, a, b) < 1e-15) {
                const double at = distance + length(e.crossing - a);
                check(at > previous && cross(b - a, e.left - e.right) > 0,
                      "Portal order or orientation");
                previous = at;
                crossed = true;
                break;
            }
            distance += length(b - a);
        }
        check(crossed, "Portal crossing missing from Theta* guide");
    }
    check(route.stops.size() == 5 && std::abs(route.length - 15.9867) < 0.001,
          "Wrong funnel tangencies");
    const auto exit = route.points[route.stops[3]], goal = route.points.back();
    check(route.stops[3] + 2 == route.points.size() &&
              length(exit - Point{9.38089, 1.861}) < 0.001 &&
              std::abs(dot(goal - exit, exit - Point{9.5, 2.5})) < 1e-8,
          "Missing direct tangent to goal");
    check(std::any_of(guide.points.begin(), guide.points.end(),
                      [](Point p) { return length(p - Point{11, 1}) < 1e-9; }) &&
              pointSegment2({11, 1}, exit, goal) > 0.1,
          "Skipped waypoint is not distinguishable");

    RoutePath reverse;
    for (auto p = guide.points.rbegin(); p != guide.points.rend(); ++p)
        reverse.append(*p, true);
    const auto back = traceChannel(lab.board, reverse);
    const auto reverseRoute =
        runRadiusFunnel(lab.board, back, goal, guide.points.front(), lab.right.radius);
    check(std::equal(c.guide.triangles.begin(), c.guide.triangles.end(),
                     back.guide.triangles.rbegin(), back.guide.triangles.rend()) &&
              std::abs(reverseRoute.length - route.length) < 1e-8,
          "Reversing the corridor changed its length");
    const auto small = runRadiusFunnel(lab.board, c, guide.points.front(), goal, 0.34);
    check(std::abs(small.length - 15.5246) < 0.001, "Funnel ignored body radius");
    auto shortGuide = gridPolyline({{13, 2}, {14, 2}});
    auto single = traceChannel(lab.board, shortGuide);
    check(single.guide.triangles.size() == 1 && single.guide.portals.empty() &&
              runRadiusFunnel(lab.board, single, {13, 2}, {14, 2}, 0.65).length == 1,
          "Single triangle funnel failed");
}
void compareRoutes(RouteMode mode) {
    MovementLab lab(MovementScene::Routes, mode), stepped(MovementScene::Routes, mode);
    const auto &comparison = *lab.routes();
    check(comparison.board.columns() == 16 && comparison.board.rows() == 10,
          "Wrong slalom dimensions");
    if (mode == RouteMode::Funnel)
        checkFunnelChannel(comparison);
    if (mode == RouteMode::Narrow) {
        check(comparison.left.radius * 2 > 1 && comparison.left.blocked &&
                  comparison.right.blocked &&
                  clearsTerrain(comparison.board, cellPoint(RouteLab::Start),
                                cellPoint(RouteLab::Start), comparison.left.radius),
              "Oversize body should be blocked by the gate, not by its spawn");
        const auto reference = gridPolyline({{9, 0}, {11, 0}});
        check(
            !tightenCorners(comparison.board, reference, SoldierRadius).points.empty() &&
                tightenCorners(comparison.board, reference, comparison.left.radius).points.empty(),
            "Gate width did not distinguish footprints");
        lab.stepToNextTurn();
        lab.step();
        check(lab.tick() == 0 && comparison.right.trail.size() == 1 && !comparison.right.arrived(),
              "Blocked route advanced or reported arrival");
        return;
    }
    if (mode == RouteMode::Grid) {
        check(length(comparison.left.plan.points[1] - comparison.right.plan.points[1]) == 0 &&
                  length(comparison.split - comparison.left.plan.points[1]) == 0 &&
                  length(comparison.leftNext - comparison.left.plan.points[2]) == 0 &&
                  length(comparison.rightNext - comparison.right.plan.points[2]) == 0 &&
                  std::abs(cross(comparison.leftNext - comparison.split,
                                 comparison.rightNext - comparison.split)) > 0,
              "Wrong first divergence");
    }
    for (const auto *trial : {&comparison.left, &comparison.right}) {
        const auto &plan = trial->plan.points;
        check(!plan.empty() && length(plan.front() - cellPoint(RouteLab::Start)) == 0 &&
                  length(plan.back() - cellPoint(RouteLab::Goal)) == 0,
              "Wrong endpoints");
        for (std::size_t i = 1; i < plan.size(); ++i) {
            check(clearsTerrain(comparison.board, plan[i - 1], plan[i], trial->radius),
                  "Unsafe planned leg");
            if (mode == RouteMode::Grid && trial == &comparison.left)
                check(gridWaypointInRange(comparison.board, plan[i - 1],
                                          {cellPoint(RouteLab::Goal), 0}) ==
                          containingCell(plan[i]),
                      "BFS baseline diverged from battle");
        }
    }
    check(comparison.right.plan.length < comparison.left.plan.length - 0.01,
          "No shortening in the slalom");
    check(mode == RouteMode::Grid ||
              comparison.right.plan.points.size() > comparison.right.plan.stops.size() + 1,
          "No rounded segment in refined route");
    stepped.stepToNextTurn();
    check(stepped.tick() > 0 &&
              (stepped.routes()->left.stopsReached || stepped.routes()->right.stopsReached),
          "Missed turn");
    for (int i = 0; i < 1800 && !lab.finished(); ++i) {
        const auto before = comparison.right.walkedLength;
        lab.step();
        check(comparison.right.walkedLength - before <=
                  SoldierFactory::stats(UnitKind::Infantry).moveSpeed / double(TicksPerSecond) +
                      1e-9,
              "Exceeded per-tick travel budget");
        for (double alpha : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const auto f = comparison.right.frame(alpha);
            check(clearsTerrain(comparison.board, f.position, f.position, comparison.right.radius),
                  "Rendering cut the corner");
        }
        if (lab.tick() == stepped.tick()) {
            check(length(comparison.left.trail.back() - stepped.routes()->left.trail.back()) <
                          1e-10 &&
                      length(comparison.right.trail.back() - stepped.routes()->right.trail.back()) <
                          1e-10,
                  "Turn jump diverged");
        }
    }
    check(comparison.left.arrived() && comparison.right.arrived(), "Failure to reach goal");
    for (const auto *trial : {&comparison.left, &comparison.right}) {
        double measured = 0;
        std::array<double, 2> nearest{100, 100};
        for (std::size_t i = 1; i < trial->trail.size(); ++i) {
            const auto a = trial->trail[i - 1], b = trial->trail[i];
            check(clearsTerrain(comparison.board, a, b, trial->radius), "Body crossed terrain");
            measured += length(b - a);
            for (std::size_t k = 0; k < nearest.size(); ++k) {
                const Point corner = k ? Point{9.5, 2.5} : Point{5.5, 6.5};
                nearest[k] =
                    std::min(nearest[k], std::sqrt(pointSegment2(corner, a, b)) - trial->radius);
            }
        }
        check(length(trial->trail.back() - cellPoint(RouteLab::Goal)) == 0 &&
                  std::abs(measured - trial->walkedLength) < 1e-9 &&
                  std::abs(measured - trial->plan.length) < 1e-8,
              "Incorrect measured length");
        std::cout << "mode " << static_cast<int>(mode) << " radius " << trial->radius << " length "
                  << measured << " corner gaps " << nearest[0] << " " << nearest[1] << '\n';
        if (mode != RouteMode::Grid && trial == &comparison.right)
            for (double gap : nearest)
                check(gap >= -1e-9 && gap < 0.002, "Body did not graze both guide-side wall ends");
    }
    const auto end = lab.tick();
    lab.stepToNextTurn();
    lab.step();
    check(lab.tick() == end, "Completed clock advanced");
}
void rejoinAfterAvoidance() {
    MovementLab lab(MovementScene::Routes, RouteMode::Rejoin),
        jumped(MovementScene::Routes, RouteMode::Rejoin);
    const auto &routes = *lab.routes();
    const auto &s = *routes.rejoin;
    const auto &seq = routes.channel->guide.triangles;
    double minGap = 100;
    bool checkedRepair = false;
    for (int k = 0; k < 900 && !lab.finished(); ++k) {
        const auto a = s.soldier.position, b = s.ally.position;
        const bool hadRoute = !s.repaired.points.empty();
        lab.step();
        check(clearsTerrain(routes.board, a, s.soldier.position, s.soldier.radius) &&
                  clearsTerrain(routes.board, b, s.ally.position, s.ally.radius),
              "Rejoin body crossed terrain");
        minGap = std::min(
            minGap, std::sqrt(pointSegment2({}, a - b, s.soldier.position - s.ally.position)) -
                        s.soldier.radius - s.ally.radius);
        check(s.gate < seq.size(), "Yielding soldier left the selected corridor");
        if (!hadRoute && !s.repaired.points.empty()) {
            const auto trace = traceTriangles(routes.channel->mesh, s.repaired);
            check(std::equal(trace.triangles.begin(), trace.triangles.end(), seq.begin() + s.gate,
                             seq.end()),
                  "Repair lost an outstanding portal");
            check(s.gate > 0 && s.gate < routes.channel->guide.portals.size() && s.offset > 0.18 &&
                      length(s.repaired.points.front() - s.soldier.position) < 1e-10 &&
                      length(s.repaired.points.back() - routes.right.plan.points.back()) < 1e-10,
                  "Repair endpoints or trigger");
            check(s.repaired.stops.size() == 3 && s.repaired.points[s.repaired.stops[0]].x > 8.5,
                  "Repaired route went back to corner A");
            for (std::size_t i = 1; i < s.repaired.points.size(); ++i)
                check(clearsTerrain(routes.board, s.repaired.points[i - 1], s.repaired.points[i],
                                    s.soldier.radius),
                      "Unsafe repaired leg");
            checkedRepair = true;
        }
    }
    check(s.finished() && checkedRepair && minGap >= -1e-9 && s.maxOffset > 0.7 &&
              s.gate == seq.size() - 1 && s.trail.size() == lab.tick() + 1,
          "Incomplete encounter or overlap");
    RoutePath walked;
    for (auto p : s.trail)
        walked.append(p, false);
    check(traceTriangles(routes.channel->mesh, walked).triangles == seq,
          "Movement skipped a portal");
    const std::vector<RejoinEvent> expected{RejoinEvent::Start,       RejoinEvent::AllyStopped,
                                            RejoinEvent::Avoiding,    RejoinEvent::Wide,
                                            RejoinEvent::AllyLeaving, RejoinEvent::NewRoute,
                                            RejoinEvent::Arrived};
    check(s.marks.size() == expected.size(), "Unexpected rejoin event count");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (i)
            jumped.stepToNextTurn();
        const auto &e = s.marks[i];
        check(e.event == expected[i] && jumped.tick() == e.tick &&
                  length(jumped.routes()->rejoin->soldier.position - e.position) < 1e-8,
              "Event jump did not reproduce normal play");
    }
    for (auto i = s.marks[1].tick; i < s.marks[4].tick; ++i)
        check(length(s.allyTrail[i] - s.allyTrail[s.marks[1].tick]) < 1e-8, "Stopped ally drifted");
    check(s.marks[4].tick - s.marks[1].tick == 2 * TicksPerSecond, "Ally hold duration changed");
    std::cout << "Rejoin: peak " << s.maxOffset << ", minimum body gap " << minGap << ", goal tick "
              << lab.tick() << '\n';
}
} // namespace
int main() {
    try {
        for (auto scene :
             {MovementScene::Shared, MovementScene::Swap, MovementScene::HeadOn,
              MovementScene::Crossing, MovementScene::Overtake, MovementScene::Stationary})
            exercise(scene);
        for (auto mode : {RouteMode::Grid, RouteMode::Corners, RouteMode::Large, RouteMode::Narrow,
                          RouteMode::Funnel})
            compareRoutes(mode);
        rejoinAfterAvoidance();
        checkParkingPrediction();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
