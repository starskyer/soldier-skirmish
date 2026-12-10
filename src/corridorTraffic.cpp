#include "corridorTraffic.h"
#include "battleNavigation.h"
#include "combat.h"
#include "discGeometry.h"
#include "steering.h"
#include "vision.h"
#include <limits>

namespace skirmish {
namespace {
constexpr double LookAhead = 8, HoldingDistance = 1.6;
constexpr Tick ReviewPeriod = TicksPerSecond / 4;
constexpr double Unknown = std::numeric_limits<double>::infinity();
bool inside(const NarrowLane &lane, Point p) {
    return std::abs(p.x - lane.centre.x) <= lane.half.x &&
           std::abs(p.y - lane.centre.y) <= lane.half.y;
}
struct Encounter {
    UnitId blocker = 0;
    Cell gate{};
    double distance = Unknown, delay = 0;
    bool alreadyInside = false;
};
Encounter encounter(const BattleState &s, const Soldier &u, const std::vector<NarrowLane> &lanes) {
    Encounter result;
    Point from = u.worldPosition;
    double walked = 0;
    for (auto i = u.nav.next; i < u.nav.route.points.size() && walked < LookAhead; ++i) {
        const Point to = u.nav.route.points[i];
        const double length = combatDistance(from, to);
        for (const auto &lane : lanes) {
            const double along = dot(to - from, lane.axis);
            if (std::abs(along) < 1e-6)
                continue;
            const auto entry = segmentBoxEntry(from, to, lane.centre, lane.half);
            if (!entry)
                continue;
            const double approach = walked + *entry * length;
            if (approach > LookAhead || approach > result.distance + 1e-6)
                continue;
            const Point heading = lane.axis * (along > 0 ? 1. : -1.);
            for (const auto &[id, other] : s.units) {
                if (other.team == u.team || !inside(lane, other.worldPosition) ||
                    !teamSeesPoint(s, u.team, other.worldPosition))
                    continue;
                if (dot(other.worldPosition - u.worldPosition, heading) <= 0)
                    continue;
                const double toward = -dot(other.velocity, heading);
                if (toward < -.1)
                    continue; // The observed unit is clearing in our direction.
                const double toClear = dot(other.worldPosition - lane.centre, heading) +
                                       dot(lane.half, lane.axis) + 2 * SoldierRadius;
                const double clearance =
                    other.stationaryTicks >= TicksPerSecond / 2
                        ? Unknown
                        : toClear / (toward > .1 ? toward : other.stats.moveSpeed);
                const double delay = clearance - approach / u.stats.moveSpeed;
                if (delay <= 0 ||
                    (std::abs(approach - result.distance) < 1e-6 && delay <= result.delay))
                    continue;
                result = {id, containingCell(other.worldPosition), approach, delay,
                          inside(lane, u.worldPosition)};
            }
        }
        walked += length;
        from = to;
    }
    return result;
}
double remaining(const Soldier &u) {
    Point from = u.worldPosition;
    double distance = 0;
    for (auto i = u.nav.next; i < u.nav.route.points.size(); ++i) {
        const auto p = u.nav.route.points[i];
        distance += combatDistance(from, p);
        from = p;
    }
    return distance;
}
void consider(const Chessboard &board, const std::vector<NarrowLane> &lanes, const BattleState &s,
              Soldier &u, EntityRef target) {
    auto &decision = u.corridor;
    decision.review = s.tick + ReviewPeriod;
    const bool wasWaiting = decision.waiting;
    decision.waiting = false;
    const auto e = encounter(s, u, lanes);
    if (!e.blocker)
        return;
    auto blocked = board.withClosedCell(e.gate);
    const auto range =
        attackRangeFor(target, cellPoint(s.bases.at(target.id - 1).center), u.stats.attackRange);
    const auto route = thetaPath(blocked, u.worldPosition, range, SoldierRadius);
    const double side = route.points.size() >= 2 ? route.length / u.stats.moveSpeed : Unknown;
    const double direct = remaining(u) / u.stats.moveSpeed;
    if (side + .2 < direct + e.delay) {
        decision.detour = std::make_shared<Chessboard>(std::move(blocked));
        decision.review = s.tick + 3 * TicksPerSecond;
        decision.lastProgress = u.worldPosition;
        u.nav = {}; // Rebuild the full Theta* + funnel route on the chosen side.
        u.passage.reset();
    } else if (!e.alreadyInside && e.distance <= HoldingDistance) {
        decision.waiting = true;
    } else
        return;
    if (!wasWaiting || decision.detour || decision.blocker != e.blocker)
        decision.decided = s.tick;
    decision.blocker = e.blocker;
    decision.gate = e.gate;
    decision.delay = e.delay;
    decision.direct = direct;
    decision.side = side;
}
} // namespace

std::vector<NarrowLane> findNarrowLanes(const Chessboard &board) {
    std::vector<NarrowLane> result;
    for (Cell axis : {Cell{1, 0}, Cell{0, 1}}) {
        auto narrow = [&](Cell p) {
            return board.walkable(p) && !board.walkable({p.x + axis.y, p.y + axis.x}) &&
                   !board.walkable({p.x - axis.y, p.y - axis.x});
        };
        for (int i = 0; i < board.size(); ++i) {
            const Cell start = board.cell(i), prev{start.x - axis.x, start.y - axis.y};
            if (!narrow(start) || narrow(prev) || !board.walkable(prev))
                continue;
            Cell end = start;
            do {
                end = {end.x + axis.x, end.y + axis.y};
            } while (narrow(end));
            if (!board.walkable(end))
                continue; // Dead ends have no opposing entrance.
            const Point span = cellPoint(end) - cellPoint(start);
            const Point dir = cellPoint(axis);
            result.push_back({cellPoint(start) + (span - dir) * .5,
                              (span + Point{1. - dir.x, 1. - dir.y}) * .5, dir});
        }
    }
    return result;
}

void chooseCorridorRoutes(const Chessboard &board, const std::vector<NarrowLane> &lanes,
                          BattleState &s, std::vector<Intent> &orders) {
    // Read only motion from the completed tick, regardless of the order of the actors below.
    for (auto &[id, unit] : s.units) {
        unit.stationaryTicks =
            dot(unit.velocity, unit.velocity) < .0036
                ? std::min<unsigned>(unit.stationaryTicks + 1, TicksPerSecond / 2)
                : 0;
    }
    for (auto &order : orders) {
        if (order.actor.kind != EntityKind::Unit)
            continue;
        auto &u = s.units.at(order.actor.id);
        if (u.kind != UnitKind::SiegeGun)
            continue;
        auto &d = u.corridor;
        if (!order.waitingForMove || !order.target || order.target->kind != EntityKind::Base ||
            !(order.target == u.target) || order.trafficAim) {
            d = {};
            continue;
        }
        if (d.detour) {
            // Stick with the chosen corridor. Reconsider only if it also stops making progress.
            if (s.tick >= d.review) {
                if (combatDistance(u.worldPosition, d.lastProgress) < .15 ||
                    u.slowTicks >= TicksPerSecond / 2) {
                    d = {};
                    u.nav = {};
                    d.review = s.tick + ReviewPeriod;
                } else {
                    d.lastProgress = u.worldPosition;
                    d.review = s.tick + TicksPerSecond;
                }
            }
            continue;
        }
        if (s.tick >= d.review && u.nav.next < u.nav.route.points.size())
            consider(board, lanes, s, u, *order.target);
        if (d.waiting) {
            u.passage.reset();
            order.waitingForMove = false;
            u.nav.progressTick = s.tick;
        }
    }
}
} // namespace skirmish
