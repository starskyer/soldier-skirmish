#include "model.h"
#include "attackBehavior.h"
#include "battleMovement.h"
#include "battleTraffic.h"
#include "combat.h"
#include "frontline.h"
#include "discGeometry.h"
#include "steering.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>

namespace skirmish {
const char *statusName(MatchStatus status) {
    switch (status) {
    case MatchStatus::Ready:
        return "ready";
    case MatchStatus::Running:
        return "running";
    case MatchStatus::Paused:
        return "paused";
    case MatchStatus::RedWon:
        return "red-won";
    case MatchStatus::BlueWon:
        return "blue-won";
    case MatchStatus::Draw:
        return "draw";
    case MatchStatus::Stopped:
        return "stopped";
    }
    throw std::invalid_argument("Unknown match status");
}
Model::Model(Chessboard board, SimulationOptions options)
    : board_(std::move(board)), options_(options),
      mesh_(options.anyAngle ? buildNavigationMesh(board_) : std::vector<MeshTriangle>{}),
      lanes_(options.predictCorridors ? findNarrowLanes(board_) : std::vector<NarrowLane>{}),
      state_(board_), vision_(board_), spawnRandom_(options.seed),
      conflictRandom_(options.seed ^ 0x9e3779b9u) {
    if (!options.spawnPeriod)
        throw std::invalid_argument("Spawn period must be positive");
    vision_.refresh(state_);
    assertInvariants();
}
UnitId Model::insert(UnitKind kind, Team team, Cell position, int hp) {
    if (!canDeploy(board_, state_, position))
        throw std::invalid_argument("Deployment cell is occupied");
    if (nextId_ == std::numeric_limits<UnitId>::max())
        throw std::overflow_error("Unit IDs exhausted");
    const auto id = nextId_;
    auto unit = SoldierFactory::create(id, kind, team, position, hp);
    unit.nextMove = state_.tick + 1;
    unit.nextAttack = state_.tick + 1;
    state_.units.emplace(id, unit);
    auto &representative = state_.occupancy[board_.index(position)];
    if (!representative)
        representative = id;
    ++nextId_;
    return id;
}
UnitId Model::deploy(UnitKind kind, Team team, Cell position, int hp) {
    if (state_.status != MatchStatus::Ready)
        throw std::logic_error("Scenario deployment is only allowed before start");
    const auto id = insert(kind, team, position, hp);
    vision_.refresh(state_);
    assertInvariants();
    return id;
}
void Model::setNavigationBeforeStart(bool anyAngle) {
    if (state_.status != MatchStatus::Ready)
        throw std::logic_error("Change navigation before starting");
    if (anyAngle != options_.anyAngle) {
        mesh_ = anyAngle ? buildNavigationMesh(board_) : std::vector<MeshTriangle>{};
        options_.anyAngle = anyAngle;
    }
}
void Model::start() {
    if (state_.status == MatchStatus::Ready)
        state_.status = MatchStatus::Running;
}
void Model::togglePause() {
    if (state_.status == MatchStatus::Running)
        state_.status = MatchStatus::Paused;
    else if (state_.status == MatchStatus::Paused)
        state_.status = MatchStatus::Running;
}
void Model::stop() {
    if (!finished(state_.status))
        state_.status = MatchStatus::Stopped;
}
bool Model::step(const ScenarioOrders &scenarioOrders) {
    if (state_.status != MatchStatus::Running)
        return false;
    if (state_.tick == std::numeric_limits<Tick>::max())
        throw std::overflow_error("Simulation clock exhausted");
    ++state_.tick;
    // Plan combat and motion from the same start positions before integrating any body.
    std::vector<Intent> intents;
    intents.reserve(state_.units.size() + 2);
    const bool revised = usesFrontlineCombat() && options_.revisedEngagement;
    for (auto &[id, unit] : state_.units) {
        auto order = AttackBehavior::combatIntent(state_, unit);
        if (revised && unit.kind == UnitKind::Archer)
            reconsiderArcherPursuit(board_, state_, unit, order);
        intents.push_back(order);
    }
    if (options_.baseAttacks)
        for (const auto &base : state_.bases)
            intents.push_back(AttackBehavior::planBase(state_, base));
    if (scenarioOrders)
        scenarioOrders(state_, intents);
    if (options_.anyAngle && !lanes_.empty())
        chooseCorridorRoutes(board_, lanes_, state_, intents);
    if (options_.anyAngle)
        coordinateTraffic(board_, state_, intents, usesFrontlineCombat());
    const auto resolved = resolveTurn(board_, state_, intents, conflictRandom_, conflictDraws_);
    const bool attackArrival = options_.attackArrivalAfter
                                   ? options_.anyAngle && state_.tick > *options_.attackArrivalAfter
                                   : revised;
    advanceBattleMovement(board_, state_, intents, options_.anyAngle ? &mesh_ : nullptr, attackArrival);
    for (const auto &action : intents)
        if (action.actor.kind == EntityKind::Base)
            state_.bases.at(action.actor.id - 1).target = action.target;
    // All hits see the same living registry. Neither projectile order nor melee order kills early.
    auto damage = advanceProjectiles(state_);
    damage.insert(damage.end(), resolved.damage.begin(), resolved.damage.end());
    for (const auto &shot : resolved.shots) {
        if (nextProjectileId_ == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("Projectile IDs exhausted");
        state_.projectiles.push_back(
            {nextProjectileId_++, shot, shot.origin, shot.origin, state_.tick});
    }
    std::map<UnitId, std::int64_t> unitDamage;
    std::array<std::int64_t, 2> baseDamage{};
    for (const auto &hit : damage) {
        if (hit.target.kind == EntityKind::Unit)
            unitDamage[hit.target.id] += hit.amount;
        else
            baseDamage.at(hit.target.id - 1) += hit.amount;
    }
    for (const auto &hit : resolved.damage) {
        const auto point = entityPosition(state_, hit.target);
        const auto &source = state_.units.at(hit.source.id);
        if (point)
            state_.impacts.push_back({*point, source.team, state_.tick, false});
    }
    for (const auto &hit : unitDamage) {
        auto &unit = state_.units.at(hit.first);
        unit.hp = static_cast<int>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(unit.hp) - hit.second));
    }
    for (int i = 0; i < 2; ++i)
        state_.bases[i].hp = static_cast<int>(std::max<std::int64_t>(
            0, static_cast<std::int64_t>(state_.bases[i].hp) - baseDamage[i]));
    for (auto it = state_.units.begin(); it != state_.units.end();) {
        if (it->second.hp == 0) {
            const auto &unit = it->second;
            state_.corpses.emplace(unit.id,
                                   Corpse{unit.id, unit.team, unit.kind, unit.worldPosition,
                                          state_.tick, state_.tick + CorpseHoldTicks});
            it = state_.units.erase(it);
        } else
            ++it;
    }
    for (const auto actor : resolved.attacks) {
        if (actor.kind == EntityKind::Base)
            state_.bases[actor.id - 1].nextAttack = state_.tick + TicksPerSecond;
        else {
            const auto found = state_.units.find(actor.id);
            if (found != state_.units.end()) {
                found->second.nextAttack = state_.tick + TicksPerSecond;
                found->second.nextMove =
                    std::max(found->second.nextMove, state_.tick + TicksPerSecond);
            }
        }
    }
    // The cell index is a representative for grid inspection. Bodies can share a cell.
    std::fill(state_.occupancy.begin(), state_.occupancy.end(), 0);
    for (const auto &[id, unit] : state_.units) {
        auto &cell = state_.occupancy[board_.index(unit.position)];
        if (!cell)
            cell = id;
    }
    const bool redDead = state_.bases[0].hp == 0, blueDead = state_.bases[1].hp == 0;
    if (redDead && blueDead)
        state_.status = MatchStatus::Draw;
    else if (redDead)
        state_.status = MatchStatus::BlueWon;
    else if (blueDead)
        state_.status = MatchStatus::RedWon;
    if (!finished(state_.status) && options_.autoSpawn)
        for (auto &base : state_.bases)
            if (state_.tick >= base.nextSpawn) {
                if (canDeploy(board_, state_, base.spawn))
                    insert(static_cast<UnitKind>(boundedRandom(spawnRandom_, 3, spawnDraws_)),
                           base.team, base.spawn);
                base.nextSpawn = state_.tick + options_.spawnPeriod;
            }
    for (auto &entry : state_.units) {
        auto &target = entry.second.target;
        if (target &&
            ((target->kind == EntityKind::Unit && !state_.units.count(target->id)) ||
             (target->kind == EntityKind::Base && state_.bases.at(target->id - 1).hp == 0)))
            target.reset();
        auto &u = entry.second;
        if (u.frontline && (!state_.units.count(u.frontline->front) || !state_.units.count(u.frontline->enemy)))
            u.frontline.reset();
        if (u.nav.firingClaim) {
            const auto at = target ? entityPosition(state_, *target) : std::nullopt;
            if (at && !u.nav.route.points.empty()) {
                const auto range = attackRangeFor(*target, *at, u.stats.attackRange);
                if (!range.contains(u.worldPosition) && range.contains(u.nav.route.points.back()))
                    continue;
            }
            u.nav.firingClaim = false;
            u.nav.firingRetry = 0;
        }
    }
    for (auto &base : state_.bases)
        if (base.target && (base.hp <= 0 || !state_.units.count(base.target->id)))
            base.target.reset();
    pruneCombatEffects(state_);
    vision_.refresh(state_);
    assertInvariants();
    return true;
}
void Model::assertInvariants() const {
    if (state_.occupancy.size() != static_cast<std::size_t>(board_.size()))
        throw std::logic_error("Occupancy size mismatch");
    std::vector<UnitId> expected(board_.size(), 0);
    for (const auto &entry : state_.units) {
        const auto &unit = entry.second;
        if (!unit.id || unit.id != entry.first || unit.id >= nextId_ || unit.hp <= 0 ||
            unit.hp > unit.stats.maxHP || !board_.walkable(unit.position))
            throw std::logic_error("Invalid unit state");
        teamIndex(unit.team);
        if (!std::isfinite(unit.worldPosition.x) || !std::isfinite(unit.worldPosition.y) ||
            containingCell(unit.worldPosition) != unit.position ||
            !clearsTerrain(board_, unit.previousPosition, unit.worldPosition, SoldierRadius))
            throw std::logic_error("Invalid continuous body position");
        auto &cell = expected[board_.index(unit.position)];
        if (!cell)
            cell = unit.id;
    }
    if (expected != state_.occupancy)
        throw std::logic_error("Unit registry and occupancy disagree");
    for (const auto &entry : state_.corpses)
        if (entry.first != entry.second.id || state_.units.count(entry.first) ||
            !std::isfinite(entry.second.position.x) || !std::isfinite(entry.second.position.y))
            throw std::logic_error("Invalid death record");
    std::set<std::uint64_t> projectileIds;
    for (const auto &p : state_.projectiles)
        if (!p.id || p.id >= nextProjectileId_ || !projectileIds.insert(p.id).second ||
            !entityPosition(state_, p.shot.target) || p.shot.damage <= 0 ||
            !std::isfinite(p.position.x) || !std::isfinite(p.position.y))
            throw std::logic_error("Invalid projectile state");
    for (const auto &base : state_.bases)
        if (base.hp < 0 || base.hp > base.maxHP)
            throw std::logic_error("Invalid base health");
    if (finished(state_.status)) {
        const auto expectedStatus =
            state_.bases[0].hp == 0
                ? (state_.bases[1].hp == 0 ? MatchStatus::Draw : MatchStatus::BlueWon)
                : MatchStatus::RedWon;
        if (expectedStatus != state_.status || (state_.bases[0].hp > 0 && state_.bases[1].hp > 0))
            throw std::logic_error("Invalid result");
    }
}
std::string Model::fingerprint() const {
    std::uint64_t hash = 14695981039346656037ull;
    const auto add = [&](std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            hash ^= value & 255;
            hash *= 1099511628211ull;
            value >>= 8;
        }
    };
    const auto addPoint = [&](Point point) {
        std::uint64_t x = 0, y = 0;
        static_assert(sizeof(x) == sizeof(point.x), "Fingerprint needs 64-bit doubles");
        std::memcpy(&x, &point.x, sizeof(x));
        std::memcpy(&y, &point.y, sizeof(y));
        add(x);
        add(y);
    };
    const auto addEntity = [&](EntityRef ref) {
        add(static_cast<int>(ref.kind));
        add(ref.id);
    };
    add(options_.seed);
    add(options_.autoSpawn);
    add(options_.anyAngle);
    if (options_.anyAngle && options_.predictCorridors)
        add(1); // Keep archived static-Theta and BFS replay fingerprints comparable.
    if (usesFrontlineCombat())
        add(1);
    if (usesFrontlineCombat() && options_.revisedEngagement)
        add(2);
    add(options_.baseAttacks);
    if (options_.anyAngle && options_.attackArrivalAfter) {
        add(1);
        add(*options_.attackArrivalAfter);
    }
    add(options_.spawnPeriod);
    add(board_.columns());
    add(board_.rows());
    for (int i = 0; i < board_.size(); ++i)
        add(board_.terrain(board_.cell(i)));
    add(state_.tick);
    add(static_cast<int>(state_.status));
    add(nextId_);
    add(nextProjectileId_);
    add(spawnDraws_);
    add(conflictDraws_);
    for (const auto &base : state_.bases) {
        add(static_cast<int>(base.team));
        add(board_.index(base.center));
        add(board_.index(base.spawn));
        add(base.hp);
        add(base.nextAttack);
        add(base.nextSpawn);
        add(base.target ? base.target->id : 0);
    }
    for (const auto &entry : state_.units) {
        const auto &unit = entry.second;
        add(unit.id);
        add(static_cast<int>(unit.team));
        add(static_cast<int>(unit.kind));
        add(board_.index(unit.position));
        add(unit.hp);
        add(unit.nextMove);
        add(unit.nextAttack);
        addPoint(unit.preferred);
        addPoint(unit.velocity);
        add(unit.waypoint.has_value());
        if (unit.waypoint) {
            add(board_.index(*unit.waypoint));
            add(board_.index(unit.routeTargetCell));
        }
        add(unit.target ? unit.target->id : 0);
        add(unit.target ? static_cast<int>(unit.target->kind) : 0);
        addPoint(unit.previousPosition);
        addPoint(unit.worldPosition);
        if (options_.anyAngle) {
            const auto &n = unit.nav;
            add(n.next);
            add(n.gate);
            add(n.retry);
            add(n.progressTick);
            add(n.stable);
            add(n.avoiding);
            add(n.firingClaim);
            add(n.firingRetry);
            addPoint({n.progressRemaining, 0});
            add(n.route.points.size());
            for (const auto p : n.route.points)
                addPoint(p);
            add(n.channel.triangles.size());
            for (auto id : n.channel.triangles)
                add(id);
            add(unit.slowTicks);
            add(unit.passageRetry);
            if (options_.predictCorridors) {
                const auto &c = unit.corridor;
                add(unit.stationaryTicks);
                add(c.review);
                add(c.decided);
                add(c.blocker);
                add(c.waiting);
                add(static_cast<bool>(c.detour));
                if (c.detour) {
                    add(board_.index(c.gate));
                    addPoint(c.lastProgress);
                }
            }
            if (usesFrontlineCombat()) {
                if (options_.revisedEngagement && unit.kind == UnitKind::Archer) {
                    add(unit.pursuit.target);
                    addPoint(unit.pursuit.lastProgress);
                    add(unit.pursuit.review);
                }
                add(unit.frontlineRetry);
                add(unit.frontline.has_value());
                if (unit.frontline) {
                    const auto &p = *unit.frontline;
                    add(static_cast<int>(p.choice));
                    add(p.front);
                    add(p.enemy);
                    add(p.decided);
                    add(p.review);
                    add(p.helperNext);
                    add(p.rearNext);
                    add(p.parked);
                    addPoint(p.targetPosition);
                    addPoint(p.progressPosition);
                    addPoint({p.clearIn, p.flankIn});
                    for (const auto *path : {&p.helper, &p.rear}) {
                        add(path->size());
                        for (Point point : *path)
                            addPoint(point);
                    }
                }
            }
            add(unit.passage.has_value());
            if (unit.passage) {
                const auto &p = *unit.passage;
                addEntity(p.target);
                add(p.helper);
                addPoint(p.parking);
                add(p.next);
                add(p.expires);
                add(p.parked);
                add(p.path.size());
                for (Point v : p.path)
                    addPoint(v);
            }
        }
    }
    add(state_.projectiles.size());
    for (const auto &p : state_.projectiles) {
        add(p.id);
        addEntity(p.shot.source);
        addEntity(p.shot.target);
        add(static_cast<int>(p.shot.team));
        add(static_cast<int>(p.shot.kind));
        addPoint(p.shot.origin);
        add(p.shot.damage);
        addPoint(p.previousPosition);
        addPoint(p.position);
        add(p.firedAt);
    }
    add(state_.corpses.size());
    for (const auto &entry : state_.corpses) {
        const auto &c = entry.second;
        add(c.id);
        add(static_cast<int>(c.team));
        add(static_cast<int>(c.kind));
        addPoint(c.position);
        add(c.diedAt);
        add(c.fadeAt);
    }
    add(state_.impacts.size());
    for (const auto &i : state_.impacts) {
        addPoint(i.position);
        add(static_cast<int>(i.team));
        add(i.tick);
        add(i.corpse);
    }
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(16) << hash;
    return out.str();
}
} // namespace skirmish
