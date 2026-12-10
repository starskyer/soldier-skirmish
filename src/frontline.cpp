#include "frontline.h"
#include "combat.h"
#include "discGeometry.h"
#include "steering.h"
#include "vision.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace skirmish {
namespace {
using Path = std::vector<Point>;
constexpr double Gap = 2 * SoldierRadius + SteeringMargin;
constexpr double NearLength = 4, ParkingLength = 2.5, FlankLength = 16;
constexpr Tick Retry = TicksPerSecond / 2;
// Give waiting the tie when the two estimates differ by less than this many seconds.
constexpr double FlankTimeMargin = .2;
double length(const Path &p) {
    double d = 0;
    for (size_t i = 1; i < p.size(); ++i)
        d += combatDistance(p[i - 1], p[i]);
    return d;
}
bool clearsDisc(Point a, Point b, Point p) {
    const Point offset = a - p;
    const double d = dot(offset, offset);
    return pointSegment2(p, a, b) + 1e-10 >= std::min(Gap * Gap, d) &&
           (d >= Gap * Gap || dot(b - a, offset) >= -1e-10);
}
struct Scene {
    const Chessboard &board;
    Point target;
    std::vector<Point> others;
    bool clear(Point a, Point b, std::optional<Point> fixed) const {
        return (!fixed || clearsDisc(a, b, *fixed)) && clearsDisc(a, b, target) &&
               clearsTerrain(board, a, b, SoldierRadius) &&
               std::all_of(others.begin(), others.end(),
                           [&](Point p) { return clearsDisc(a, b, p); });
    }
};

// The start is continuous. Its neighbours and subsequent nodes use the world's quarter-cell
// lattice. Attack searches terminate at the first reachable firing position; parking searches
// enumerate a small disc.
struct Reachable {
    const Scene &scene;
    Point start;
    std::optional<Point> fixed;
    int width, height, ox, oy, root;
    std::vector<double> cost;
    std::vector<int> parent, visited;
    int seat = -1;
    Point endpoint{};
    Point point(int i) const {
        return i == root ? start : Point{(ox + i % width) * .25, (oy + i / width) * .25};
    }
    Reachable(const Scene &s, Point origin, std::optional<Point> body, double budget, double attackRange,
              double keepRange = 1e9)
        : scene(s), start(origin), fixed(body) {
        const int x = int(std::lround(start.x * 4)), y = int(std::lround(start.y * 4)),
                  rad = int(std::ceil(budget * 4)) + 1;
        ox = std::max(-1, x - rad);
        oy = std::max(-1, y - rad);
        width = std::min(s.board.columns() * 4 - 3, x + rad) - ox + 1;
        height = std::min(s.board.rows() * 4 - 3, y + rad) - oy + 1;
        // Use the exact starting centre for the nearest lattice node (including on replans).
        root = (y - oy) * width + x - ox;
        cost.assign(width * height, 1e9);
        parent.assign(cost.size(), -1);
        const auto heuristic = [&](Point p) {
            return attackRange > 0 ? std::max(0., combatDistance(p, s.target) - attackRange) : 0.;
        };
        using Entry = std::pair<double, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
        cost[root] = 0;
        parent[root] = root;
        queue.emplace(heuristic(start), root);
        while (!queue.empty()) {
            const auto [estimate, i] = queue.top();
            queue.pop();
            const Point a = point(i);
            const double h = heuristic(a);
            if (estimate > cost[i] + h + 1e-9)
                continue;
            if (attackRange > 0 && cost[i] + h <= budget && h <= .36) {
                const Point end = AttackRange{s.target, attackRange}.nearestInRange(a);
                if (scene.clear(a, end, fixed)) {
                    seat = i;
                    endpoint = end;
                    return;
                }
            }
            visited.push_back(i);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = i % width + dx, ny = i / width + dy;
                    if (nx < 0 || nx >= width || ny < 0 || ny >= height)
                        continue;
                    const int j = ny * width + nx;
                    const Point b = point(j);
                    const double d = cost[i] + combatDistance(a, b);
                    if (d >= cost[j] - 1e-9 || d + heuristic(b) > budget + 1e-9 ||
                        combatDistance(b, s.target) > keepRange + 1e-9 || !scene.clear(a, b, fixed))
                        continue;
                    cost[j] = d;
                    parent[j] = i;
                    queue.emplace(d + heuristic(b), j);
                }
        }
    }
    Path route(int i) const {
        if (i < 0)
            return {};
        Path chain{point(i)};
        while (i != root) {
            i = parent[i];
            chain.push_back(point(i));
        }
        std::reverse(chain.begin(), chain.end());
        if (seat >= 0 && combatDistance(chain.back(), endpoint) > 1e-8)
            chain.push_back(endpoint);
        Path path{start};
        for (size_t n = 0; n + 1 < chain.size();) {
            size_t j = chain.size() - 1;
            while (j > n + 1 && !scene.clear(chain[n], chain[j], fixed))
                --j;
            path.push_back(chain[j]);
            n = j;
        }
        return path;
    }
};

double clearTime(const BattleState &s, Team team, const Soldier &enemy,
                 const std::vector<Intent> &orders) {
    std::vector<std::pair<double, int>> hits;
    const auto target = EntityRef::unit(enemy.id);
    const auto add = [&](int damage, Tick next, double flight) {
        for (int n = 0; n * damage < enemy.hp; ++n)
            hits.emplace_back(double(std::max(s.tick, next) - s.tick) / TicksPerSecond + n + flight,
                              damage);
    };
    const auto flight = [&](Point origin, ProjectileKind kind) {
        return std::max(0., combatDistance(origin, enemy.worldPosition) - ProjectileUnitHitRadius) /
               projectileSpeed(kind);
    };
    for (const auto &p : s.projectiles)
        if (p.shot.team == team && p.shot.target == target)
            hits.emplace_back(flight(p.position, p.shot.kind), p.shot.damage);
    for (const auto &a : orders) {
        if (!(a.target == target) || a.trafficAim)
            continue;
        if (a.actor.kind == EntityKind::Base) {
            const auto &base = s.bases.at(a.actor.id - 1);
            if (base.team == team && base.damage > 0 &&
                combatDistance(cellPoint(base.center), enemy.worldPosition) <= base.range)
                add(base.damage, base.nextAttack,
                    flight(cellPoint(base.center), ProjectileKind::BaseBolt));
        } else {
            const auto &u = s.units.at(a.actor.id);
            if (u.team == team && u.stats.unitDamage > 0 &&
                combatDistance(u.worldPosition, enemy.worldPosition) <= u.stats.attackRange + 1e-9)
                add(u.stats.unitDamage, u.nextAttack,
                    u.kind == UnitKind::Archer ? flight(u.worldPosition, ProjectileKind::Arrow)
                                               : 0.);
        }
    }
    std::sort(hits.begin(), hits.end());
    int hp = enemy.hp;
    for (auto [t, damage] : hits)
        if ((hp -= damage) <= 0)
            return t;
    return std::numeric_limits<double>::infinity();
}

Scene firingScene(const Chessboard &board, const BattleState &state, const Soldier &actor,
                  const Soldier &enemy, double budget, UnitId helper = 0) {
    Scene scene{board, enemy.worldPosition, {}};
    for (const auto &[id, unit] : state.units) {
        if (id != actor.id && id != helper && id != enemy.id &&
            combatDistance(actor.worldPosition, unit.worldPosition) < budget + Gap &&
            (unit.team == actor.team || teamSeesPoint(state, actor.team, unit.worldPosition)))
            scene.others.push_back(unit.worldPosition);
        if (id != actor.id && id != helper && unit.team == actor.team &&
            unit.nav.firingClaim && unit.target == EntityRef::unit(enemy.id) &&
            !unit.nav.route.points.empty())
            scene.others.push_back(unit.nav.route.points.back());
        if (id == actor.id || unit.team != actor.team || !unit.frontline)
            continue;
        const auto &other = *unit.frontline;
        if (other.choice != FrontlineChoice::Wait && !other.rear.empty())
            scene.others.push_back(other.rear.back());
        if (!other.helper.empty())
            scene.others.push_back(other.helper.back());
    }
    return scene;
}
double localFiringTime(const Chessboard &board, const BattleState &state, const Soldier &archer,
                       const Soldier &enemy) {
    const Scene scene = firingScene(board, state, archer, enemy, NearLength);
    const Reachable search(scene, archer.worldPosition, std::nullopt, NearLength,
                           archer.stats.attackRange);
    if (search.seat < 0)
        return std::numeric_limits<double>::infinity();
    return length(search.route(search.seat)) / archer.stats.moveSpeed;
}

FrontlinePlan planFrontline(const Chessboard &board, const BattleState &state,
                            const Soldier &rearUnit, const Soldier &frontUnit, const Soldier &enemy,
                            const std::vector<Intent> &orders, bool mayYield) {
    FrontlinePlan plan;
    plan.front = frontUnit.id;
    plan.enemy = enemy.id;
    plan.targetPosition = enemy.worldPosition;
    plan.decided = state.tick;
    plan.review = state.tick + TicksPerSecond;
    plan.progressPosition = rearUnit.worldPosition;
    const Point rear = rearUnit.worldPosition, front = frontUnit.worldPosition;
    if (combatDistance(rear, enemy.worldPosition) <= rearUnit.stats.attackRange + 1e-9)
        return plan;
    Scene scene = firingScene(board, state, rearUnit, enemy, FlankLength, frontUnit.id);
    const auto findAttackPosition = [&](Point blocker, double budget) {
        Reachable graph(scene, rear, blocker, budget, rearUnit.stats.attackRange);
        return graph.route(graph.seat);
    };
    plan.rear = findAttackPosition(front, NearLength);
    if (plan.rear.size() >= 2) {
        plan.choice = FrontlineChoice::Approach;
        return plan;
    }
    // The helper must reach its slot with the rear stationary; then search with the slot occupied.
    if (mayYield) {
        const Reachable parking(scene, front, rear, ParkingLength, 0, frontUnit.stats.attackRange);
        double best = 1e9;
        for (int i : parking.visited) {
            if (parking.cost[i] < .1)
                continue;
            const Point slot = parking.point(i);
            if (combatDistance(slot, front) / frontUnit.stats.moveSpeed >= best)
                continue;
            auto path = findAttackPosition(slot, NearLength);
            if (path.size() < 2)
                continue;
            auto helper = parking.route(i);
            const double time = length(helper) / frontUnit.stats.moveSpeed +
                                length(path) / rearUnit.stats.moveSpeed;
            if (time < best) {
                best = time;
                plan.choice = FrontlineChoice::Yield;
                plan.helper = std::move(helper);
                plan.rear = std::move(path);
            }
        }
        if (plan.choice == FrontlineChoice::Yield)
            return plan;
    }
    plan.rear = findAttackPosition(front, FlankLength);
    plan.clearIn = clearTime(state, rearUnit.team, enemy, orders);
    plan.flankIn = plan.rear.empty() ? -1. : length(plan.rear) / rearUnit.stats.moveSpeed;
    plan.choice = plan.flankIn >= 0 && plan.flankIn + FlankTimeMargin < plan.clearIn
                      ? FrontlineChoice::Flank
                      : FrontlineChoice::Wait;
    return plan;
}
using Orders = std::map<UnitId, Intent *>;
void hold(Intent &a) {
    a.kind = ActionKind::Wait;
    a.waitingForMove = false;
    a.trafficAim.reset();
}
bool follow(const Chessboard &board, const BattleState &s, const Soldier &u, Intent &order,
            const Path &path, size_t &next, std::optional<AttackRange> stayInRange = {}) {
    while (next + 1 < path.size() && combatDistance(u.worldPosition, path[next]) < .035)
        ++next;
    if (next >= path.size() || (stayInRange && !stayInRange->contains(path[next])) ||
        !clearsTerrain(board, u.worldPosition, path[next], SoldierRadius))
        return false;
    for (const auto &[id, other] : s.units)
        if (id != u.id && (other.team == u.team || teamSeesPoint(s, u.team, other.worldPosition)) &&
            !clearsDisc(u.worldPosition, path[next], other.worldPosition))
            return false;
    hold(order);
    order.trafficAim = path[next];
    return true;
}
bool apply(const Chessboard &board, BattleState &s, Soldier &rear, const Orders &orders,
           const std::set<UnitId> &busy) {
    auto &p = *rear.frontline;
    auto &request = *orders.at(rear.id);
    const auto enemy = s.units.find(p.enemy), front = s.units.find(p.front);
    if (!request.waitingForMove || request.trafficAim || busy.count(rear.id) ||
        !(request.target == EntityRef::unit(p.enemy)) || enemy == s.units.end() ||
        front == s.units.end())
        return false;
    const Point target = enemy->second.worldPosition;
    const auto &f = front->second;
    auto &fo = *orders.at(f.id);
    if (!(fo.target == request.target) || fo.trafficAim ||
        combatDistance(f.worldPosition, target) > f.stats.attackRange + 1e-9 ||
        combatDistance(target, p.targetPosition) > .3)
        return false;
    if (p.choice == FrontlineChoice::Wait) {
        if (s.tick >= p.decided + Retry)
            return false;
        hold(request);
        return true;
    }
    if (p.rear.empty() || combatDistance(p.rear.back(), target) > rear.stats.attackRange + 1e-9)
        return false;
    if (p.choice == FrontlineChoice::Yield) {
        if (busy.count(f.id) || p.helper.empty() ||
            combatDistance(p.helper.back(), target) > f.stats.attackRange + 1e-9)
            return false;
        if (!p.parked && combatDistance(f.worldPosition, p.helper.back()) > .025) {
            // Let an already prepared first shot resolve. Later ticks respect its movement lock.
            if (s.tick < f.nextMove || (s.tick == p.decided && fo.kind == ActionKind::Attack)) {
                hold(request);
                return true;
            }
            if (s.tick - p.decided > 3 * TicksPerSecond ||
                !follow(board, s, f, fo, p.helper, p.helperNext,
                        AttackRange{target, double(f.stats.attackRange)}))
                return false;
            hold(request);
            return true;
        }
        if (!p.parked) {
            p.parked = true;
            p.progressPosition = rear.worldPosition;
            p.review = s.tick + TicksPerSecond;
        }
    }
    if (s.tick >= p.review) {
        if (combatDistance(rear.worldPosition, p.progressPosition) < .12)
            return false;
        p.progressPosition = rear.worldPosition;
        p.review = s.tick + TicksPerSecond;
    }
    return follow(board, s, rear, request, p.rear, p.rearNext);
}
const Soldier *blockingAlly(const BattleState &s, const Soldier &rear, const Soldier &enemy,
                            const Orders &orders) {
    const Soldier *best = nullptr;
    double nearest = NearLength;
    for (const auto &[id, f] : s.units) {
        if (id == rear.id || f.team != rear.team || !f.stats.unitDamage ||
            !(orders.at(id)->target == EntityRef::unit(enemy.id)) || orders.at(id)->trafficAim ||
            combatDistance(f.worldPosition, enemy.worldPosition) > f.stats.attackRange + 1e-9)
            continue;
        const Point at = f.worldPosition;
        const double d = combatDistance(rear.worldPosition, at);
        if (d >= nearest ||
            dot(at - rear.worldPosition, enemy.worldPosition - rear.worldPosition) <= 0)
            continue;
        bool blocks = pointSegment2(at, rear.worldPosition, enemy.worldPosition) < Gap * Gap;
        Point from = rear.worldPosition;
        double walked = 0;
        for (auto i = rear.nav.next;
             !blocks && i < rear.nav.route.points.size() && walked < NearLength; ++i) {
            const Point to = rear.nav.route.points[i];
            blocks = pointSegment2(at, from, to) < Gap * Gap;
            walked += combatDistance(from, to);
            from = to;
        }
        if (blocks) {
            best = &f;
            nearest = d;
        }
    }
    return best;
}
void reserve(const Soldier &u, std::set<UnitId> &busy) {
    busy.insert(u.id);
    if (u.frontline->choice == FrontlineChoice::Yield)
        busy.insert(u.frontline->front);
}
} // namespace
void reconsiderArcherPursuit(const Chessboard &board, const BattleState &state, Soldier &archer,
                           Intent &order) {
    auto &watch = archer.pursuit;
    if (!order.waitingForMove || !order.target || order.target->kind != EntityKind::Unit ||
        !(order.target == archer.target) || archer.passage || archer.frontline ||
        archer.corridor.waiting || state.tick < archer.nextAttack) {
        watch = {};
        return;
    }
    const auto current = order.target->id;
    if (watch.target != current || combatDistance(watch.lastProgress, archer.worldPosition) >= .15) {
        watch = {current, archer.worldPosition, state.tick + TicksPerSecond};
        return;
    }
    if (state.tick < watch.review)
        return;
    watch.review = state.tick + Retry;
    // A short traffic pause is normal. Compare firing paths only after sustained lack of
    // progress, and only if this archer can personally acquire another enemy.
    UnitId best = 0;
    double bestTime = std::numeric_limits<double>::infinity();
    for (const auto &[id, other] : state.units) {
        if (other.team == archer.team || id == current ||
            combatDistance(archer.worldPosition, other.worldPosition) > archer.stats.visionRange + 1e-9)
            continue;
        const double time = localFiringTime(board, state, archer, other);
        if (time < bestTime) {
            best = id;
            bestTime = time;
        }
    }
    constexpr double SwitchAdvantageSeconds = .5;
    if (best && bestTime + SwitchAdvantageSeconds <
                    localFiringTime(board, state, archer, state.units.at(current))) {
        order.target = EntityRef::unit(best);
        watch = {};
    }
}

void coordinateFrontline(const Chessboard &board, BattleState &s,
                         const std::vector<Intent> &intents, const Orders &orders,
                         std::set<UnitId> &busy) {
    for (auto &[id, u] : s.units) {
        if (!u.frontline)
            continue;
        if (apply(board, s, u, orders, busy))
            reserve(u, busy);
        else {
            const bool review = u.frontline->choice == FrontlineChoice::Wait;
            u.frontline.reset();
            u.nav = {};
            u.frontlineRetry = review ? s.tick : s.tick + Retry / 2;
        }
    }
    for (auto &[id, u] : s.units) {
        const auto &order = *orders.at(id);
        if (busy.count(id) || !u.stats.unitDamage || !order.waitingForMove || order.trafficAim ||
            !order.target || order.target->kind != EntityKind::Unit || s.tick < u.frontlineRetry)
            continue;
        const auto &enemy = s.units.at(order.target->id);
        const auto *front = blockingAlly(s, u, enemy, orders);
        if (!front)
            continue;
        u.frontlineRetry = s.tick + Retry;
        u.frontline = planFrontline(board, s, u, *front, enemy, intents, !busy.count(front->id));
        if (u.frontline->choice != FrontlineChoice::Direct && apply(board, s, u, orders, busy)) {
            u.nav = {};
            reserve(u, busy);
        } else
            u.frontline.reset();
    }
}
} // namespace skirmish
