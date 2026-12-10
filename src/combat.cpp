#include "combat.h"
#include "discGeometry.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace skirmish {
namespace {
// Sweep in relative coordinates, including the target's movement during this tick.
std::optional<double> hitCircle(Point from, Point to, double radius) {
    const double c = dot(from, from) - radius * radius;
    if (c <= 0)
        return 0.0;
    const auto delta = to - from;
    const double a = dot(delta, delta), b = 2 * dot(from, delta);
    const double discriminant = b * b - 4 * a * c;
    const double error = 8 * std::numeric_limits<double>::epsilon() * (b * b + 4 * a * c);
    if (a <= 1e-20 || discriminant < -error)
        return std::nullopt;
    const double t = (-b - std::sqrt(std::max(0., discriminant))) / (2 * a);
    return t >= -1e-12 && t <= 1 + 1e-12 ? std::optional<double>(std::clamp(t, 0., 1.))
                                         : std::nullopt;
}
} // namespace
double combatDistance(Point a, Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
Point AttackRange::nearestOnTarget(Point p) const {
    return {std::clamp(p.x, centre.x - halfExtent, centre.x + halfExtent),
            std::clamp(p.y, centre.y - halfExtent, centre.y + halfExtent)};
}
double AttackRange::distanceToTarget(Point p) const {
    return combatDistance(p, nearestOnTarget(p));
}
bool AttackRange::contains(Point p) const {
    return distanceToTarget(p) <= reach + 1e-9;
}
Point AttackRange::nearestInRange(Point p) const {
    const auto foot = nearestOnTarget(p);
    const double d = combatDistance(p, foot);
    return d <= reach ? p : foot + (p - foot) * (reach / d);
}
std::optional<double> AttackRange::firstEntry(Point from, Point to) const {
    if (contains(from))
        return 0.;
    if (halfExtent == 0)
        return hitCircle(from - centre, to - centre, reach);
    // The rounded rectangle is the union of two strips and the four corner discs.
    std::optional<double> first;
    const auto include = [&](std::optional<double> t) {
        if (t && (!first || *t < *first))
            first = t;
    };
    include(segmentBoxEntry(from, to, centre, {halfExtent + reach, halfExtent}));
    include(segmentBoxEntry(from, to, centre, {halfExtent, halfExtent + reach}));
    for (int sx : {-1, 1})
        for (int sy : {-1, 1}) {
            const Point corner = centre + Point{sx * halfExtent, sy * halfExtent};
            include(hitCircle(from - corner, to - corner, reach));
        }
    return first;
}
double distanceToBase(Point point, const Base &base) {
    return AttackRange{cellPoint(base.center), 0, BaseRadius}.distanceToTarget(point);
}
double projectileSpeed(ProjectileKind kind) {
    switch (kind) {
    case ProjectileKind::Arrow:
        return 6.0;
    case ProjectileKind::Shell:
        return 5.0;
    case ProjectileKind::BaseBolt:
        return 8.0;
    }
    throw std::invalid_argument("Unknown projectile kind");
}
std::optional<Point> entityPosition(const BattleState &state, EntityRef entity) {
    if (entity.kind == EntityKind::Base) {
        if (entity.id < 1 || entity.id > 2)
            return std::nullopt;
        return cellPoint(state.bases[entity.id - 1].center);
    }
    const auto living = state.units.find(entity.id);
    if (living != state.units.end())
        return living->second.worldPosition;
    const auto corpse = state.corpses.find(entity.id);
    return corpse == state.corpses.end() ? std::nullopt
                                         : std::optional<Point>(corpse->second.position);
}
std::vector<DamageEvent> advanceProjectiles(BattleState &state) {
    std::vector<DamageEvent> damage;
    auto end =
        std::remove_if(state.projectiles.begin(), state.projectiles.end(), [&](Projectile &p) {
            p.previousPosition = p.position;
            if (p.firedAt >= state.tick)
                return false; // A new shot first moves in the following tick.
            const auto target = entityPosition(state, p.shot.target);
            if (!target)
                throw std::logic_error("Projectile lost its target/death record");
            Point before = *target;
            bool alive = false;
            if (p.shot.target.kind == EntityKind::Unit) {
                const auto unit = state.units.find(p.shot.target.id);
                alive = unit != state.units.end();
                if (alive)
                    before = unit->second.previousPosition;
            } else
                alive = state.bases.at(p.shot.target.id - 1).hp > 0;
            const auto direction = before - p.position;
            const double length = std::hypot(direction.x, direction.y);
            // Direct homing, with no turning limit, inertia, wall collision or retargeting.
            const double travel = projectileSpeed(p.shot.kind) / TicksPerSecond;
            const auto next =
                length > 1e-12 ? p.position + direction * (travel / length) : p.position;
            const auto hit = p.shot.target.kind == EntityKind::Base
                                 ? segmentSquareEntry(p.position, next, *target, BaseRadius + 0.5)
                                 : hitCircle(p.position - before, next - *target, ProjectileUnitHitRadius);
            if (!hit) {
                p.position = next;
                return false;
            }
            const auto point = interpolate(p.position, next, *hit);
            state.impacts.push_back({point, p.shot.team, state.tick, !alive});
            if (alive)
                damage.push_back({p.shot.source, p.shot.target, p.shot.damage});
            else if (p.shot.target.kind == EntityKind::Unit)
                state.corpses.at(p.shot.target.id).fadeAt =
                    std::max(state.corpses.at(p.shot.target.id).fadeAt, state.tick + 15);
            return true;
        });
    state.projectiles.erase(end, state.projectiles.end());
    return damage;
}
void pruneCombatEffects(BattleState &state) {
    std::set<UnitId> incoming;
    for (const auto &p : state.projectiles)
        if (p.shot.target.kind == EntityKind::Unit)
            incoming.insert(p.shot.target.id);
    for (auto it = state.corpses.begin(); it != state.corpses.end();) {
        auto &corpse = it->second;
        if (incoming.count(corpse.id))
            corpse.fadeAt = std::max(corpse.fadeAt, state.tick + 15);
        if (state.tick >= corpse.fadeAt + CorpseFadeTicks)
            it = state.corpses.erase(it);
        else
            ++it;
    }
    state.impacts.erase(
        std::remove_if(state.impacts.begin(), state.impacts.end(),
                       [&](const Impact &i) { return state.tick >= i.tick + ImpactTicks; }),
        state.impacts.end());
}
} // namespace skirmish
