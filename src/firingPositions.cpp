#include "firingPositions.h"
#include "battleNavigation.h"
#include "combat.h"
#include "discGeometry.h"
#include "steering.h"
#include <tuple>

namespace skirmish {
namespace {
constexpr double Spacing = 2 * SoldierRadius + SteeringMargin;
double distance(Point a, Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// A route to the far side may cross into range sooner. Claim the position where combat
// would actually stop the walker, including a segment that crosses the range and leaves it.
RoutePath untilInRange(const RoutePath &route, AttackRange range) {
    RoutePath result;
    if (route.points.empty())
        return result;
    result.append(route.points.front(), false);
    for (std::size_t i = 1; i < route.points.size(); ++i) {
        const Point a = route.points[i - 1], b = route.points[i];
        if (auto enter = range.firstEntry(a, b)) {
            result.append(interpolate(a, b, *enter), true);
            return result;
        }
        result.append(b, false);
    }
    if (range.contains(result.points.back()))
        return result;
    return {};
}
std::vector<Point> boundaryCandidates(AttackRange range, Point start,
                                      const std::vector<Point> &occupied) {
    std::vector<Point> candidates{range.nearestInRange(start)};
    const Point target = range.centre;
    const double h = range.halfExtent, r = range.reach;
    // Straight sides exist only for a building. A point target has four quarter circles.
    for (bool vertical : {false, true})
        for (int sign : {-1, 1}) {
            if (h == 0)
                continue;
            const double edge = (vertical ? target.x : target.y) + sign * (h + r);
            const double centre = vertical ? target.y : target.x;
            const double nearest = std::clamp(vertical ? start.y : start.x, centre - h, centre + h);
            const auto add = [&](double along) {
                along = std::clamp(along, centre - h, centre + h);
                candidates.push_back(vertical ? Point{edge, along} : Point{along, edge});
            };
            add(nearest);
            // Sliding along an edge can clear a neighbour by exactly one body spacing.
            for (Point p : occupied) {
                const double offset = (vertical ? p.x : p.y) - edge;
                if (std::abs(offset) >= Spacing)
                    continue;
                const double tangent = std::sqrt(Spacing * Spacing - offset * offset);
                add((vertical ? p.y : p.x) - tangent);
                add((vertical ? p.y : p.x) + tangent);
            }
            for (double step = .25; step <= 2 * h + .25; step += .25) {
                add(nearest - step);
                add(nearest + step);
            }
        }
    constexpr double quarterTurn = 1.5707963267948966;
    const int steps = std::max(1, static_cast<int>(std::ceil(quarterTurn * r / .25)));
    for (int sx : {-1, 1})
        for (int sy : {-1, 1}) {
            const Point centre = target + Point{sx * h, sy * h};
            for (int i = 0; i <= steps; ++i) {
                const double angle = i * quarterTurn / steps;
                candidates.push_back(centre +
                                     Point{sx * r * std::cos(angle), sy * r * std::sin(angle)});
            }
            // Exact intersections with another body's spacing disc can leave a very narrow slot.
            for (Point p : occupied) {
                const Point delta = p - centre;
                const double d = distance(p, centre);
                if (d < 1e-10 || d > r + Spacing || d < std::abs(r - Spacing))
                    continue;
                const Point axis = delta * (1 / d);
                const double along = (r * r + d * d - Spacing * Spacing) / (2 * d);
                const double side = std::sqrt(std::max(0., r * r - along * along));
                for (int sign : {-1, 1}) {
                    const Point offset = axis * along + Point{-axis.y, axis.x} * (sign * side);
                    if (sx * offset.x >= -1e-9 && sy * offset.y >= -1e-9)
                        candidates.push_back(centre + offset);
                }
            }
        }
    return candidates;
}
} // namespace

void refreshFiringClaims(BattleState &state, const std::vector<Intent> &intents) {
    auto &units = state.units;
    for (const auto &order : intents) {
        if (order.actor.kind != EntityKind::Unit)
            continue;
        auto &u = units.at(order.actor.id);
        auto &n = u.nav;
        if (!order.waitingForMove || !order.target || order.trafficAim ||
            !(order.target == u.target)) {
            n.firingClaim = false;
            n.firingRetry = 0;
            continue;
        }
        if (!n.firingClaim)
            continue;
        const auto target = entityPosition(state, *order.target);
        const Point p = n.route.points.back();
        if (!target || !attackRangeFor(*order.target, *target, u.stats.attackRange).contains(p) ||
            std::any_of(units.begin(), units.end(), [&](const auto &entry) {
                const auto &other = entry.second;
                return other.id != u.id && dot(other.velocity, other.velocity) < .01 &&
                       distance(other.worldPosition, p) < Spacing - 1e-7;
            })) {
            n.firingClaim = false;
            n.firingRetry = 0;
        }
    }
}

RoutePath findFiringApproach(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                             const BattleState &state, const Soldier &unit, EntityRef ref,
                             AttackRange range) {
    const Point start = unit.worldPosition;
    const auto &nav = unit.nav;
    std::vector<Point> occupied;
    for (const auto &[id, other] : state.units) {
        if (id == unit.id)
            continue;
        occupied.push_back(other.worldPosition);
        if (other.team == unit.team && other.target == ref && other.nav.firingClaim)
            occupied.push_back(other.nav.route.points.back());
        if (other.team == unit.team && other.frontline && ref == EntityRef::unit(other.frontline->enemy)) {
            const auto &p = *other.frontline;
            if (p.choice != FrontlineChoice::Wait && !p.rear.empty())
                occupied.push_back(p.rear.back());
            if (p.front != unit.id && !p.helper.empty())
                occupied.push_back(p.helper.back());
        }
    }
    const auto available = [&](Point p) {
        return std::none_of(occupied.begin(), occupied.end(),
                            [&](Point q) { return distance(p, q) < Spacing - 1e-7; });
    };
    auto candidates = boundaryCandidates(range, start, occupied);
    candidates.push_back(nav.route.points.back());
    std::sort(candidates.begin(), candidates.end(), [&](Point a, Point b) {
        return std::make_tuple(distance(start, a), a.x, a.y) <
               std::make_tuple(distance(start, b), b.x, b.y);
    });
    candidates.erase(std::unique(candidates.begin(), candidates.end(),
                                 [](Point a, Point b) { return distance(a, b) < 1e-9; }),
                     candidates.end());
    RoutePath best;
    const auto consider = [&](Point p) {
        const double lower = distance(start, p);
        if (lower > 2 * FiringApproachDistance ||
            (!best.points.empty() && lower >= best.length - 1e-8))
            return;
        if (!available(p) || !clearsTerrain(board, p, p, SoldierRadius))
            return;
        RoutePath route;
        if (clearsTerrain(board, start, p, SoldierRadius)) {
            route.append(start, false);
            route.append(p, true);
        } else {
            route = runRadiusFunnel(board, mesh, nav.channel, start, p, SoldierRadius, nav.gate);
            if (route.points.empty()) {
                route = thetaPointPath(board, start, p, SoldierRadius, 2 * FiringApproachDistance);
                if (auto channel = tryTraceTriangles(mesh, route);
                    channel && !channel->triangles.empty()) {
                    auto smooth = runRadiusFunnel(board, mesh, *channel, start, p, SoldierRadius);
                    if (!smooth.points.empty() && smooth.length < route.length)
                        route = std::move(smooth);
                }
            }
        }
        auto actual = untilInRange(route, range);
        if (actual.points.size() >= 2 && available(actual.points.back()) &&
            (best.points.empty() || actual.length < best.length - 1e-8))
            best = std::move(actual);
    };
    for (Point p : candidates) {
        if (!best.points.empty() && distance(start, p) >= best.length - 1e-8)
            break;
        consider(p);
    }
    // Keep an already reachable approach if a narrow opening fell between our edge samples.
    if (best.points.empty() && nav.next < nav.route.points.size() &&
        clearsTerrain(board, start, nav.route.points[nav.next], SoldierRadius)) {
        RoutePath tail;
        tail.append(start, false);
        for (std::size_t i = nav.next; i < nav.route.points.size(); ++i)
            tail.append(nav.route.points[i], false);
        auto actual = untilInRange(tail, range);
        if (actual.points.size() >= 2 && available(actual.points.back()))
            best = std::move(actual);
    }
    // Move along the local tangent and project back onto the straight or curved boundary.
    for (double step = .125; !best.points.empty() && step >= .0078125; step *= .5) {
        const Point centre = best.points.back();
        const Point normal = centre - range.nearestOnTarget(centre);
        const double length = std::hypot(normal.x, normal.y);
        if (length < 1e-9)
            break;
        const Point tangent{-normal.y / length, normal.x / length};
        for (int sign : {-1, 1})
            consider(range.nearestInRange(centre + tangent * (sign * step)));
    }
    return best;
}
} // namespace skirmish
