#include "routeLab.h"
#include "battleMovement.h"
#include "battleNavigation.h"
#include "discGeometry.h"
#include "soldier.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <tuple>

namespace skirmish {
namespace {
double distance(Point a, Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
Chessboard slalom(bool narrow) {
    constexpr int width = 16, height = 10;
    std::vector<int> terrain(width * height, 0);
    for (int y = 0; y <= 6; ++y)
        terrain[y * width + 5] = 1;
    for (int y = narrow ? 1 : 3; y < height; ++y)
        terrain[y * width + 10] = 1;
    return Chessboard(width, height, std::move(terrain));
}

std::vector<Cell> battlefieldRoute(const Chessboard &board, Cell start, Cell goal) {
    std::vector<Cell> route{start};
    while (route.back() != goal) {
        const auto next = gridWaypointInRange(board, cellPoint(route.back()), {cellPoint(goal), 0});
        if (!next || std::find(route.begin(), route.end(), *next) != route.end())
            throw std::logic_error("No advancing BFS waypoint in route experiment");
        route.push_back(*next);
    }
    return route;
}

double trialRadius(RouteMode mode) {
    return mode == RouteMode::Large || mode == RouteMode::Narrow || mode == RouteMode::Funnel ||
                   mode == RouteMode::Rejoin
               ? 0.65
               : SoldierRadius;
}
} // namespace

RouteTrial::RouteTrial(RoutePath route, Point start, double body)
    : plan(std::move(route)), trail{start}, radius(body), blocked(plan.points.empty()) {}

void RouteTrial::step(const Chessboard &board) {
    tickStart = trail.size() - 1;
    if (finished())
        return;
    double budget = SoldierFactory::stats(UnitKind::Infantry).moveSpeed / double(TicksPerSecond);
    while (budget > 1e-12 && !arrived()) {
        const Point from = trail.back(), goal = plan.points[next];
        const double remaining = distance(from, goal);
        const bool reached = remaining <= budget + 1e-12;
        const Point to = reached ? goal : interpolate(from, goal, budget / remaining);
        if (!clearsTerrain(board, from, to, radius)) {
            blocked = true;
            return;
        }
        const double travel = distance(from, to);
        walkedLength += travel;
        trail.push_back(to);
        budget -= travel;
        if (!reached)
            break;
        const auto at = next++;
        if (stopsReached < plan.stops.size() && at == plan.stops[stopsReached]) {
            ++stopsReached;
            break;
        }
    }
}

// Rendering follows the same subsegments as the swept disc, including during a partial tick.
TrailFrame RouteTrial::frame(double alpha) const {
    double tickDistance = 0;
    for (std::size_t i = tickStart + 1; i < trail.size(); ++i)
        tickDistance += distance(trail[i - 1], trail[i]);
    double advance = tickDistance * std::clamp(alpha, 0.0, 1.0);
    const double travelled = walkedLength - tickDistance + advance;
    for (std::size_t i = tickStart + 1; i < trail.size(); ++i) {
        const double leg = distance(trail[i - 1], trail[i]);
        if (advance < leg)
            return {interpolate(trail[i - 1], trail[i], advance / leg), i - 1, travelled};
        advance -= leg;
    }
    return {trail.back(), trail.size() - 1, walkedLength};
}

RouteLab::RouteLab(RouteMode selection)
    : mode(selection), board(slalom(mode == RouteMode::Narrow)),
      left(mode == RouteMode::Grid
               ? gridPolyline(battlefieldRoute(board, Start, Goal))
               : thetaPath(board, cellPoint(Start), {cellPoint(Goal), 0}, trialRadius(mode)),
           cellPoint(Start), trialRadius(mode)),
      channel(mode == RouteMode::Funnel || mode == RouteMode::Rejoin
                  ? std::optional{traceChannel(board, left.plan)}
                  : std::nullopt),
      right(channel
                ? runRadiusFunnel(board, *channel, cellPoint(Start), cellPoint(Goal), left.radius)
            : mode == RouteMode::Grid
                ? thetaPath(board, cellPoint(Start), {cellPoint(Goal), 0}, left.radius)
                : tightenCorners(board, left.plan, left.radius),
            cellPoint(Start), left.radius) {
    if (channel && !right.blocked) {
        channel->pulled = traceTriangles(channel->mesh, right.plan);
        if (channel->pulled.triangles != channel->guide.triangles)
            throw std::logic_error("Funnel path left the selected channel");
    }
    if (mode == RouteMode::Rejoin)
        rejoin.emplace(right.plan, right.radius);
    split = cellPoint(Start);
    std::size_t i = 1, j = 1;
    while (i < left.plan.points.size() && j < right.plan.points.size()) {
        leftNext = left.plan.points[i];
        rightNext = right.plan.points[j];
        const Point a = leftNext - split, b = rightNext - split;
        if (std::abs(cross(a, b)) > 1e-10 || dot(a, b) <= 0)
            break;
        const double a2 = dot(a, a), b2 = dot(b, b);
        split = a2 <= b2 ? leftNext : rightNext;
        if (a2 <= b2)
            ++i;
        if (b2 <= a2)
            ++j;
    }
}
void RouteLab::step() {
    if (rejoin) {
        rejoin->step(board, *channel, right.plan);
        return;
    }
    left.step(board);
    right.step(board);
}
} // namespace skirmish
