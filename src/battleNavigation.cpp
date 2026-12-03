#include "battleNavigation.h"
#include "combat.h"
#include "discGeometry.h"
#include "firingPositions.h"
#include "steering.h"
#include <limits>
#include <queue>
#include <tuple>

namespace skirmish {
namespace {
double distance(Point a, Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
RoutePath search(const Chessboard &board, Point start, AttackRange target, double radius,
                 const std::function<bool(Point)> &goalAvailable,
                 std::optional<double> pointLimit) {
    if (!clearsTerrain(board, start, start, radius))
        return {};
    const Cell origin = containingCell(start);
    const int first =
        distance(start, cellPoint(origin)) < 1e-12 ? board.index(origin) : board.size();
    const auto point = [&](int id) { return id == first ? start : cellPoint(board.cell(id)); };
    const auto heuristic = [&](Point p) {
        return std::max(0., target.distanceToTarget(p) - target.reach);
    };
    std::vector<int> parent(board.size() + 1, -1);
    std::vector<double> cost(parent.size(), std::numeric_limits<double>::infinity());
    std::vector<bool> closed(parent.size());
    using Entry = std::tuple<double, double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    parent[first] = first;
    cost[first] = 0;
    open.emplace(heuristic(start), heuristic(start), first);
    while (!open.empty()) {
        const int current = std::get<2>(open.top());
        open.pop();
        if (closed[current])
            continue;
        const Point here = point(current), end = target.nearestInRange(here);
        if ((pointLimit || target.reach > 0 || distance(here, end) < 1e-10) &&
            (!pointLimit || cost[current] + distance(here, end) <= *pointLimit) &&
            (!goalAvailable || goalAvailable(end)) && clearsTerrain(board, here, end, radius)) {
            std::vector<Point> rev;
            for (int i = current; i != first; i = parent[i])
                rev.push_back(point(i));
            RoutePath result;
            result.append(start, true);
            for (auto i = rev.rbegin(); i != rev.rend(); ++i)
                result.append(*i, true);
            result.append(end, true);
            return result;
        }
        closed[current] = true;
        const Cell cell = containingCell(here);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const Cell next{cell.x + dx, cell.y + dy};
                if (!board.walkable(next))
                    continue;
                const int id = board.index(next);
                const Point dest = cellPoint(next);
                if (closed[id] || !clearsTerrain(board, here, dest, radius))
                    continue;
                const int ancestor = parent[current];
                const int via =
                    ancestor != current && clearsTerrain(board, point(ancestor), dest, radius)
                        ? ancestor
                        : current;
                const double g = cost[via] + distance(point(via), dest);
                const double h = heuristic(dest);
                if (g + 1e-10 >= cost[id] || (pointLimit && g + h > *pointLimit))
                    continue;
                parent[id] = via;
                cost[id] = g;
                open.emplace(g + h, h, id);
            }
    }
    return {};
}
} // namespace
RoutePath thetaPath(const Chessboard &board, Point start, AttackRange target, double radius,
                    const std::function<bool(Point)> &goalAvailable) {
    return search(board, start, target, radius, goalAvailable, std::nullopt);
}
RoutePath thetaPointPath(const Chessboard &board, Point start, Point goal, double radius,
                         double maxLength) {
    return search(board, start, {goal, 0}, radius, {}, maxLength);
}
namespace {
bool pull(const Chessboard &board, const std::vector<MeshTriangle> &mesh, Soldier &unit,
          Point goal) {
    auto &n = unit.nav;
    auto path =
        runRadiusFunnel(board, mesh, n.channel, unit.worldPosition, goal, SoldierRadius, n.gate);
    if (path.points.size() < 2)
        return false;
    auto actual = tryTraceTriangles(mesh, path);
    if (!actual || !std::equal(actual->triangles.begin(), actual->triangles.end(),
                               n.channel.triangles.begin() + n.gate, n.channel.triangles.end()))
        return false;
    n.route = std::move(path);
    n.next = 1;
    n.pulled = true;
    return true;
}
void plan(const Chessboard &board, const std::vector<MeshTriangle> &mesh, const BattleState &state,
          Soldier &unit, AttackRange target, const char *reason, bool alternate) {
    auto &n = unit.nav;
    n = {};
    n.reason = reason;
    n.plannedAt = state.tick;
    n.retry = state.tick + TicksPerSecond / 2;
    n.progressTick = state.tick;
    std::function<bool(Point)> available;
    if (alternate)
        available = [&](Point p) {
            for (const auto &[id, other] : state.units)
                if (id != unit.id && distance(other.worldPosition, p) < 2 * SoldierRadius + .02)
                    return false;
            return true;
        };
    n.route = thetaPath(board, unit.worldPosition, target, SoldierRadius, available);
    if (n.route.points.size() < 2)
        return;
    auto channel = tryTraceTriangles(mesh, n.route);
    if (channel && !channel->triangles.empty()) {
        n.channel = std::move(*channel);
        pull(board, mesh, unit, n.route.points.back());
    }
    n.progressRemaining = n.route.length;
}
struct Follow {
    std::optional<Point> aim;
    double offset, remaining;
};
Follow follow(const Chessboard &board, Soldier &unit) {
    auto &n = unit.nav;
    const auto &p = n.route.points;
    const Point pos = unit.worldPosition;
    double nearest = std::numeric_limits<double>::infinity(), scan = 0;
    Point foot = p[n.next - 1];
    for (std::size_t i = n.next; i < p.size() && scan < 2; ++i) {
        const Point edge = p[i] - p[i - 1];
        const double t = std::clamp(dot(pos - p[i - 1], edge) / dot(edge, edge), 0., 1.);
        const Point candidate = p[i - 1] + edge * t;
        const double d = distance(candidate, pos);
        if (d <= nearest + 1e-9) {
            nearest = d;
            foot = candidate;
            n.next = i;
        }
        scan += distance(candidate, p[i]);
    }
    Follow f{std::nullopt, nearest, 0};
    Point from = foot;
    for (std::size_t i = n.next; i < p.size(); ++i) {
        const double len = distance(from, p[i]), ahead = 1.4 - f.remaining;
        if (ahead > 1e-9) {
            const Point aim = len > ahead ? interpolate(from, p[i], ahead / len) : p[i];
            if (clearsTerrain(board, pos, aim, SoldierRadius))
                f.aim = aim;
            else if (!f.aim && clearsTerrain(board, pos, p[n.next], SoldierRadius))
                f.aim = p[n.next];
        }
        f.remaining += len;
        from = p[i];
    }
    if (!f.aim) {
        // A tangent can be hidden after a sidestep even when the near part of its leg is clear.
        const double leg = distance(foot, p[n.next]);
        for (double step = std::min(1.4, leg) * .5; step > .005; step *= .5) {
            const Point aim = interpolate(foot, p[n.next], step / leg);
            if (distance(pos, aim) > .005 && clearsTerrain(board, pos, aim, SoldierRadius)) {
                f.aim = aim;
                break;
            }
        }
        if (!f.aim && nearest > .005 && clearsTerrain(board, pos, foot, SoldierRadius))
            f.aim = foot;
    }
    return f;
}
} // namespace
Point navigateBattle(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                     const BattleState &state, Soldier &unit, const Intent &intent) {
    auto &n = unit.nav;
    if (!intent.waitingForMove || !intent.target) {
        n.firingClaim = false;
        n.firingRetry = 0;
        n.route = {};
        n.channel = {};
        n.pulled = false;
        n.avoiding = false;
        n.retry = 0;
        n.status = intent.kind == ActionKind::Attack ? "attacking" : "holding / cooldown";
        return {};
    }
    const auto ref = *intent.target;
    const bool base = ref.kind == EntityKind::Base;
    const Point target =
        base ? cellPoint(state.bases.at(ref.id - 1).center) : state.units.at(ref.id).worldPosition;
    const auto range = attackRangeFor(ref, target, unit.stats.attackRange);
    const bool changed = !(unit.target == intent.target);
    if (changed || (n.route.points.size() < 2 && state.tick >= n.retry))
        plan(board, mesh, state, unit, range, changed ? "target changed" : "plan to range",
             false);
    else if (n.route.points.size() >= 2 &&
             !range.contains(n.route.points.back()) && state.tick >= n.retry)
        plan(board, mesh, state, unit, range, "target moved", false);
    if (n.route.points.size() < 2) {
        n.status = "no route / retry";
        return {};
    }
    auto f = follow(board, unit);
    if (f.remaining + .12 < n.progressRemaining) {
        n.progressTick = state.tick;
        n.progressRemaining = f.remaining;
    }
    const auto &seq = n.channel.triangles;
    auto gate = std::find_if(seq.begin() + n.gate, seq.end(),
                             [&](auto id) { return containsPoint(mesh[id], unit.worldPosition); });
    const bool inChannel = gate != seq.end();
    if (inChannel)
        n.gate = static_cast<std::size_t>(gate - seq.begin());
    const bool stuck = state.tick - n.progressTick >= TicksPerSecond;
    const bool settled = n.avoiding && n.stable >= 5;
    if (state.tick >= n.retry &&
        (stuck || !f.aim || (!seq.empty() && !inChannel) || (settled && f.offset > .18))) {
        const Point goal = n.route.points.back();
        if (!stuck && inChannel && pull(board, mesh, unit, goal)) {
            n.reason = "rejoined corridor";
            n.plannedAt = state.tick;
            n.retry = state.tick + TicksPerSecond / 2;
            n.avoiding = false;
            n.progressRemaining = n.route.length;
        } else {
            plan(board, mesh, state, unit, range,
                 stuck ? "blocked / new approach" : "corridor lost", stuck);
        }
        if (n.route.points.size() < 2) {
            n.status = "no route / retry";
            return {};
        }
        f = follow(board, unit);
    } else if (settled && f.offset <= .18)
        n.avoiding = false;
    if (f.remaining + f.offset <= FiringApproachDistance && !n.firingClaim) {
        if (state.tick >= n.firingRetry) {
            auto approach = findFiringApproach(board, mesh, state, unit, ref, range);
            if (!approach.points.empty()) {
                n.route = std::move(approach);
                auto channel = tryTraceTriangles(mesh, n.route);
                n.channel = channel.value_or(ChannelTraversal{});
                n.next = 1;
                n.gate = 0;
                n.pulled = false;
                n.firingClaim = true;
                n.progressRemaining = n.route.length;
                n.progressTick = state.tick;
                if (n.plannedAt != state.tick)
                    n.reason = "firing position";
                n.plannedAt = state.tick;
                f = follow(board, unit);
            }
            n.firingRetry = state.tick + TicksPerSecond / 3;
        }
        if (!n.firingClaim) {
            n.status = "waiting for firing position";
            return {};
        }
    }
    if (!f.aim) {
        n.status = "no clear waypoint";
        return {};
    }
    n.status = "following";
    const Point delta = *f.aim - unit.worldPosition;
    const double d = std::hypot(delta.x, delta.y);
    return d > 1e-10 ? delta * std::min<double>(TicksPerSecond, unit.stats.moveSpeed / d) : Point{};
}
} // namespace skirmish
