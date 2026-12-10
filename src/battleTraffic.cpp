#include "battleTraffic.h"
#include "combat.h"
#include "discGeometry.h"
#include "frontline.h"
#include "steering.h"
#include <array>
#include <queue>
#include <set>

namespace skirmish {
namespace {
constexpr double Gap = 2 * SoldierRadius + SteeringMargin;
constexpr double LookAhead = 4.5;
constexpr Tick Retry = TicksPerSecond / 2;
using Orders = std::map<UnitId, Intent *>;

double length(Point d) {
    return std::hypot(d.x, d.y);
}

bool clearsBody(Point a, Point b, Point centre) {
    // Bodies may start inside the courtesy margin. Permit motion out of it.
    const Point offset = a - centre;
    const double limit = std::min(Gap * Gap, dot(offset, offset));
    return pointSegment2(centre, a, b) + 1e-10 >= limit &&
           (limit >= Gap * Gap || dot(b - a, offset) >= -1e-10);
}

struct Neighbour {
    UnitId id;
    Point at;
};
struct Neighbourhood {
    const Chessboard &board;
    std::vector<Neighbour> bodies;

    bool clear(Point a, Point b) const {
        return clearsTerrain(board, a, b, SoldierRadius) &&
               std::all_of(bodies.begin(), bodies.end(),
                           [&](const auto &n) { return clearsBody(a, b, n.at); });
    }
};

// Temporary quarter-cell samples around the blocked unit. Each edge, including shortcuts
// and the final connection back to the continuous route, is swept with the actual radius.
std::vector<Point> findPassage(const Neighbourhood &area, Point start, Point exit) {
    constexpr double spacing = .25;
    constexpr int half = 20, width = 2 * half + 1, centre = half * width + half;
    const auto point = [&](int id) {
        return start + Point{(id % width - half) * spacing, (id / width - half) * spacing};
    };
    std::array<int, width * width> parent;
    parent.fill(-1);
    parent[centre] = centre;
    using Entry = std::pair<double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    open.emplace(length(exit - start), centre);
    while (!open.empty()) {
        const int cur = open.top().second;
        open.pop();
        const Point from = point(cur);
        if (area.clear(from, exit)) {
            std::vector<Point> rev{exit};
            for (int v = cur; v != centre; v = parent[v])
                rev.push_back(point(v));
            std::vector<Point> route;
            Point at = start;
            for (int i = static_cast<int>(rev.size()) - 1; i >= 0;) {
                int next = 0;
                while (next < i && !area.clear(at, rev[next]))
                    ++next;
                route.push_back(rev[next]);
                at = rev[next];
                i = next - 1;
            }
            return route;
        }
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = cur % width + dx, y = cur / width + dy;
                if (x < 0 || x >= width || y < 0 || y >= width)
                    continue;
                const int id = y * width + x;
                if (parent[id] >= 0 || !area.clear(from, point(id)))
                    continue;
                parent[id] = cur;
                open.emplace(length(exit - point(id)), id);
            }
    }
    return {};
}

bool inRange(const BattleState &state, const Soldier &helper, const Intent &order, Point p) {
    if (!order.target || order.waitingForMove)
        return false;
    const auto centre = entityPosition(state, *order.target);
    return centre && attackRangeFor(*order.target, *centre, helper.stats.attackRange).contains(p);
}

std::optional<TrafficPassage> propose(const Chessboard &board, const BattleState &state,
                                      const Soldier &unit, const Orders &orders,
                                      const std::set<UnitId> &busy) {
    const Point start = unit.worldPosition;
    Neighbourhood area{board, {}};
    for (const auto &[id, other] : state.units)
        if (id != unit.id && length(other.worldPosition - start) < 8.5)
            area.bodies.push_back({id, other.worldPosition});

    // Look for a point back on the route beyond the first obstructed stretch.
    std::vector<UnitId> obstructions;
    double travelled = 0, first = 0;
    Point a = start;
    std::optional<Point> exit;
    for (std::size_t i = unit.nav.next; i < unit.nav.route.points.size() && !exit; ++i) {
        const Point end = unit.nav.route.points[i];
        const Point edge = end - a;
        const double len = length(edge);
        for (double done = 0; done < len && travelled < LookAhead;) {
            const double step = std::min({.25, len - done, LookAhead - travelled});
            done += step;
            travelled += step;
            const Point p = a + edge * (done / len);
            bool occupied = false;
            for (const auto &n : area.bodies) {
                if (length(n.at - p) >= Gap + .025)
                    continue;
                occupied = true;
                if (obstructions.empty())
                    first = travelled;
                if (std::find(obstructions.begin(), obstructions.end(), n.id) == obstructions.end())
                    obstructions.push_back(n.id);
            }
            if (!occupied && !obstructions.empty() && travelled >= first + 1.5 &&
                clearsTerrain(board, p, p, SoldierRadius)) {
                exit = p;
                break;
            }
        }
        if (travelled >= LookAhead)
            break;
        a = end;
    }
    if (!exit)
        return {};
    TrafficPassage pass{*orders.at(unit.id)->target, 0, {}, {}, 0, state.tick + TicksPerSecond * 5};
    pass.path = findPassage(area, start, *exit);
    if (!pass.path.empty())
        return pass;
    for (UnitId id : obstructions) {
        const auto &helper = state.units.at(id);
        const auto &order = *orders.at(id);
        if (helper.team != unit.team || busy.count(id) || length(helper.velocity) > .12 ||
            !inRange(state, helper, order, helper.worldPosition))
            continue;
        auto slot = std::find_if(area.bodies.begin(), area.bodies.end(),
                                 [&](auto n) { return n.id == id; });
        const Point old = slot->at;
        // Find a safe move for the helper, then check the requester's entire detour with
        // the helper occupying its proposed destination.
        Neighbourhood parking{board, {{unit.id, start}}};
        for (const auto &n : area.bodies)
            if (n.id != id)
                parking.bodies.push_back(n);
        constexpr double diag = .7071067811865475;
        constexpr Point directions[] = {{-1, 0},        {1, 0},        {0, -1},       {0, 1},
                                        {-diag, -diag}, {diag, -diag}, {-diag, diag}, {diag, diag}};
        for (double step : {.25, .5, .75}) {
            for (Point dir : directions) {
                const Point side = old + dir * step;
                if (!inRange(state, helper, order, side) || !parking.clear(old, side))
                    continue;
                slot->at = side;
                pass.path = findPassage(area, start, *exit);
                if (!pass.path.empty()) {
                    pass.helper = id;
                    pass.parking = side;
                    return pass;
                }
            }
        }
        slot->at = old;
    }
    return {};
}

bool applyPassage(const Chessboard &board, BattleState &state, Soldier &unit,
                  const Orders &orders) {
    auto &p = *unit.passage;
    auto &request = *orders.at(unit.id);
    if (state.tick >= p.expires || !request.waitingForMove || !(request.target == p.target))
        return false;
    while (p.next < p.path.size() && length(unit.worldPosition - p.path[p.next]) < .09)
        ++p.next;
    if (p.next == p.path.size() ||
        !clearsTerrain(board, unit.worldPosition, p.path[p.next], SoldierRadius))
        return false;
    if (p.helper) {
        const auto found = state.units.find(p.helper);
        if (found == state.units.end())
            return false;
        auto &helper = found->second;
        auto &order = *orders.at(helper.id);
        if (!inRange(state, helper, order, p.parking) ||
            !inRange(state, helper, order, helper.worldPosition))
            return false;
        p.parked = length(helper.worldPosition - p.parking) < .035;
        if (!p.parked && state.tick >= helper.nextMove) {
            if (!clearsTerrain(board, helper.worldPosition, p.parking, SoldierRadius))
                return false;
            order.kind = ActionKind::Wait;
            order.trafficAim = p.parking;
        }
    }
    request.trafficAim = p.path[p.next];
    return true;
}
} // namespace

void coordinateTraffic(const Chessboard &board, BattleState &state, std::vector<Intent> &intents, bool frontline) {
    const bool checkFront = frontline &&
        (std::any_of(intents.begin(), intents.end(), [](const Intent &a) {
             return a.waitingForMove && a.target && a.target->kind == EntityKind::Unit;
         }) || std::any_of(state.units.begin(), state.units.end(), [](const auto &entry) {
             return entry.second.frontline.has_value();
         }));
    if (!checkFront && std::none_of(state.units.begin(), state.units.end(), [&](const auto &entry) {
            const auto &u = entry.second;
            return u.passage || (u.slowTicks >= TicksPerSecond / 4 && state.tick >= u.passageRetry);
        }))
        return;
    Orders orders;
    for (auto &action : intents)
        if (action.actor.kind == EntityKind::Unit)
            orders.emplace(action.actor.id, &action);
    std::set<UnitId> busy;
    for (auto &[id, u] : state.units) {
        if (!u.passage)
            continue;
        if (applyPassage(u.corridor.detour ? *u.corridor.detour : board, state, u, orders)) {
            busy.insert(id);
            if (u.passage->helper)
                busy.insert(u.passage->helper);
        } else {
            u.passage.reset();
            u.nav = {};
            u.passageRetry = state.tick + Retry;
        }
    }
    if (checkFront)
        coordinateFrontline(board, state, intents, orders, busy);
    for (auto &[id, u] : state.units) {
        const auto &order = *orders.at(id);
        if (busy.count(id) || u.slowTicks < TicksPerSecond / 4 || state.tick < u.passageRetry ||
            !order.waitingForMove || !order.target || !(order.target == u.target))
            continue;
        u.passageRetry = state.tick + Retry;
        const auto &walkable = u.corridor.detour ? *u.corridor.detour : board;
        u.passage = propose(walkable, state, u, orders, busy);
        if (u.passage && applyPassage(walkable, state, u, orders)) {
            busy.insert(id);
            if (u.passage->helper)
                busy.insert(u.passage->helper);
        } else
            u.passage.reset();
    }
}
} // namespace skirmish
