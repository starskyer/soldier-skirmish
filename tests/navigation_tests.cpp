#include "attackBehavior.h"
#include "battleMovement.h"
#include "battleNavigation.h"
#include "battleTraffic.h"
#include "combat.h"
#include "combatDemo.h"
#include "discGeometry.h"
#include "model.h"
#include "steering.h"
#include <iostream>
#include <set>

using namespace skirmish;
namespace {
void check(bool pass, const char *message) {
    if (!pass)
        throw std::runtime_error(message);
}
void checkMesh(const Chessboard &board) {
    const auto mesh = buildNavigationMesh(board);
    check(mesh.size() == 96, "Default battle should contain 96 triangles");
    double area = 0;
    for (const auto &t : mesh)
        area += cross(t[1] - t[0], t[2] - t[0]) * .5;
    check(area == 292, "Incorrect walkable area");
    for (int i = 0; i < board.size(); ++i) {
        const auto p = cellPoint(board.cell(i));
        const bool covered = std::any_of(mesh.begin(), mesh.end(),
                                         [&](const auto &t) { return containsPoint(t, p); });
        check(covered == board.walkable(board.cell(i)), "Wall or base classified as ground");
    }
    const Chessboard pinch(2, 2, {0, 1, 1, 0});
    check(buildNavigationMesh(pinch).size() == 4,
          "Corner-touching islands not triangulated separately");
    check(thetaPath(pinch, {0, 0}, {{1, 1}, 0}, SoldierRadius).points.empty(),
          "Point contact admitted a disc");
}
void checkBattle(Chessboard board) {
    SimulationOptions options;
    options.seed = 42;
    Model model(board, options);
    model.start();
    bool pulledBends = false, steered = false, shortened = false;
    std::set<std::string> reasons;
    for (int tick = 0; tick < 10000 && !finished(model.state().status); ++tick) {
        model.step();
        for (const auto &[id, u] : model.state().units) {
            const auto &n = u.nav;
            if (reasons.insert(n.reason).second && std::string(n.reason) == "rejoined corridor")
                std::cout << "First corridor repair, seed 42: tick " << model.state().tick
                          << ", unit " << id << '\n';
            if (!n.pulled || n.route.points.size() < 3)
                continue;
            pulledBends = true;
            steered |= std::string(n.status) == "avoiding";
            if (!shortened && u.target && u.target->kind == EntityKind::Base && n.gate == 0) {
                auto target = cellPoint(model.state().bases.at(u.target->id - 1).center);
                auto guide = thetaPath(board, n.route.points.front(),
                                       attackRangeFor(*u.target, target, u.stats.attackRange),
                                       SoldierRadius);
                shortened = !guide.points.empty() && n.route.length + .001 < guide.length;
            }
        }
    }
    check(finished(model.state().status) && pulledBends && steered && shortened,
          "Expected a completed battle with real funnel bends, shortening and avoidance");
    check(reasons.count("target moved") != 0, "Moving target did not invalidate its endpoint");
}
void checkSiegeCornerRecovery(const Chessboard &board) {
    // Start on the old seed-42 route, then reproduce the siege gun's offset after avoidance.
    // Combat can now kill the gun before it reaches this corner in the full match.
    const auto mesh = buildNavigationMesh(board);
    BattleState state(board);
    const auto add = [&](UnitId id, Team team, Point p) -> Soldier & {
        auto soldier = SoldierFactory::create(id, UnitKind::SiegeGun, team, containingCell(p));
        soldier.previousPosition = soldier.worldPosition = p;
        return state.units.emplace(id, soldier).first->second;
    };
    add(1, Team::Red, {16.256, 13.9841});
    auto &gun = add(6, Team::Blue, {18, 16});
    add(8, Team::Blue, {16.3481, 15.0563});
    for (state.tick = 1; state.tick <= 600; ++state.tick) {
        if (state.tick == 2) {
            gun.worldPosition = {17.218, 14.39138};
            gun.position = containingCell(gun.worldPosition);
        }
        const auto order = AttackBehavior::combatIntent(state, gun);
        std::vector<Intent> orders;
        for (const auto &[id, unit] : state.units)
            orders.push_back(id == gun.id ? order
                                          : Intent{EntityRef::unit(id), ActionKind::Wait,
                                                   unit.position, unit.position, std::nullopt});
        coordinateTraffic(board, state, orders);
        advanceBattleMovement(board, state, orders, &mesh);
        if (gun.worldPosition.y < 10.5)
            return;
    }
    check(false, "Siege gun failed to recover at the recorded wall corner");
}
void checkTraffic(const Chessboard &board) {
    SimulationOptions options;
    options.seed = 19;
    Model model(board, options);
    model.start();
    UnitId requester = 0, helper = 0;
    Point exit{};
    bool waitedForCooldown = false, movedAside = false, parked = false, passed = false;
    while (!finished(model.state().status) && model.state().tick < 5000 && !passed) {
        const Tick tick = model.state().tick + 1;
        Tick nextMove = 0, nextAttack = 0;
        if (helper && model.state().units.count(helper)) {
            const auto &old = model.state().units.at(helper);
            nextMove = old.nextMove;
            nextAttack = old.nextAttack;
        }
        model.step();
        const auto &state = model.state();
        if (!requester) {
            for (const auto &[id, u] : state.units)
                if (u.passage && u.passage->helper) {
                    requester = id;
                    helper = u.passage->helper;
                    exit = u.passage->path.back();
                    break;
                }
            continue;
        }
        const auto &rear = state.units.at(requester);
        const auto &front = state.units.at(helper);
        if (!rear.passage) {
            passed = std::hypot(rear.worldPosition.x - exit.x, rear.worldPosition.y - exit.y) < .15;
            break;
        }
        check(front.team == rear.team, "Requested an enemy to yield");
        check(pointSegment2({}, rear.previousPosition - front.previousPosition,
                            rear.worldPosition - front.worldPosition) >=
                  4 * SoldierRadius * SoldierRadius - 1e-9,
              "Traffic participants overlapped");
        if (tick < nextMove && !rear.passage->parked) {
            waitedForCooldown = true;
            check(dot(front.velocity, front.velocity) < 1e-10, "Helper moved during attack lock");
        }
        if (dot(front.velocity, front.velocity) > 1e-8) {
            movedAside = true;
            check(front.nextAttack == nextAttack, "Helper attacked while stepping aside");
        }
        parked |= rear.passage->parked;
    }
    check(waitedForCooldown && movedAside && parked && passed,
          "Expected a legal sidestep followed by the requester clearing the passage");
}
void checkFiringPositions() {
    auto model = makeFiringDemo();
    model.start();
    model.step();
    std::vector<Point> goals;
    for (const auto &[id, u] : model.state().units) {
        check(u.nav.firingClaim && u.target == EntityRef::base(Team::Blue),
              "Missing base attack position");
        const Point p = u.nav.route.points.back();
        for (Point prior : goals)
            check(std::hypot(p.x - prior.x, p.y - prior.y) >=
                      2 * SoldierRadius + SteeringMargin - 1e-7,
                  "Two units claimed overlapping positions on the same tick");
        goals.push_back(p);
    }
    std::map<UnitId, Tick> entered;
    std::set<UnitId> fired;
    while (!finished(model.state().status) && model.state().tick < 600) {
        model.step();
        const auto &s = model.state();
        for (const auto &[id, u] : s.units)
            if (distanceToBase(u.worldPosition, s.bases[1]) <= u.stats.attackRange + 1e-9) {
                entered.emplace(id, s.tick);
                check(!u.nav.firingClaim, "Unit kept its old claim after entering range");
            }
        for (const auto &p : s.projectiles)
            if (p.firedAt == s.tick && fired.insert(p.shot.source.id).second)
                check(s.tick == entered.at(p.shot.source.id) + 1,
                      "Unit continued to its intended position instead of firing");
    }
    check(fired.size() == 3, "All three approaching siege guns should fire");
}

void checkMovingFiringTarget() {
    const auto demo = makeFiringDemo();
    const auto &board = demo.board();
    BattleState state(board);
    state.units.emplace(1, SoldierFactory::create(1, UnitKind::Archer, Team::Red, {6, 8}));
    state.units.emplace(2, SoldierFactory::create(2, UnitKind::Archer, Team::Red, {5, 8}));
    auto &enemy =
        state.units.emplace(3, SoldierFactory::create(3, UnitKind::Infantry, Team::Blue, {8, 8}))
            .first->second;
    state.units.at(1).worldPosition.x = 5.8;
    const auto advance = [&]() {
        ++state.tick;
        std::vector<Intent> intents;
        for (const auto &[id, u] : state.units) {
            auto i = AttackBehavior::combatIntent(state, u);
            if (id == 3)
                i.waitingForMove = false; // Move the target explicitly between snapshots.
            intents.push_back(i);
        }
        advanceBattleMovement(board, state, intents, &demo.navigationMesh());
    };
    advance();
    auto &lead = state.units.at(1);
    auto &rear = state.units.at(2);
    check(lead.nav.firingClaim && rear.nav.firingClaim && lead.target == EntityRef::unit(3) &&
              rear.target == lead.target,
          "Archers should independently aim at the same enemy");
    const Point a = lead.nav.route.points.back(), b = rear.nav.route.points.back();
    check(std::hypot(a.x - b.x, a.y - b.y) >= 2 * SoldierRadius + SteeringMargin - 1e-7,
          "Unit target positions overlapped");
    enemy.worldPosition.x += .5;
    enemy.position = containingCell(enemy.worldPosition);
    advance();
    check(lead.nav.firingClaim &&
              combatDistance(lead.nav.route.points.back(), enemy.worldPosition) <= 2 + 1e-9,
          "Moving target left the shooter's claimed position out of range");
    check(rear.target == EntityRef::unit(3),
          "Rear archer lost the tracked target still visible to the lead archer");
    enemy.worldPosition.x = lead.worldPosition.x + 1.5;
    enemy.position = containingCell(enemy.worldPosition);
    advance();
    check(!lead.nav.firingClaim && dot(lead.velocity, lead.velocity) == 0,
          "Archer did not stop when the target stepped into range");
}

void checkPursuit() {
    const auto demo = makeFiringDemo();
    BattleState state(demo.board());
    const auto add = [&](UnitId id, Team team, Cell cell) -> Soldier & {
        return state.units.emplace(id, SoldierFactory::create(id, UnitKind::Archer, team, cell))
            .first->second;
    };
    auto &actor = add(1, Team::Red, {6, 5});
    auto &a = add(2, Team::Blue, {8, 7});
    auto &b = add(3, Team::Blue, {7, 5});
    state.tick = 1;
    const auto decide = [&] { return AttackBehavior::combatIntent(state, actor); };
    const auto targetA = EntityRef::unit(a.id);
    const auto targetB = EntityRef::unit(b.id);
    const auto base = EntityRef::base(Team::Blue);

    actor.target = targetA;
    check(decide().target == targetB, "The corner of the old square was still in attack range");
    a.worldPosition = {7.2, 6.6};
    auto intent = decide();
    check(intent.target == targetA && intent.kind == ActionKind::Attack,
          "Closer enemy displaced a target on the circular attack boundary");
    a.worldPosition.x = 8.4;
    actor.nextAttack = 2;
    check(decide().target == targetA, "Unit switched before it could attack the new target");
    ++state.tick;
    intent = decide();
    check(intent.target == targetB && intent.kind == ActionKind::Attack,
          "Unit missed a ready attack while chasing");
    b.worldPosition.x = 8.3;
    check(decide().target == targetA, "Unit switched between two out-of-range targets");

    state.units.erase(b.id);
    a.worldPosition = {9.009, 5};
    check(!teamSeesPoint(state, Team::Red, a.worldPosition) && decide().target == base,
          "Rounded cells or enemy sight kept an unseen target alive");
    auto &scout = add(4, Team::Red, {10, 6});
    check(decide().target == targetA, "Friendly sight did not sustain pursuit");
    actor.target = base;
    check(decide().target == base, "Acquired a new target from distant team sight");
    actor.target = targetA;
    a.worldPosition = {8.4, 8.2};
    check(decide().target == targetA, "Shared pursuit excluded its circular boundary");
    a.worldPosition.x += .001;
    check(decide().target == base, "Friendly sight bypassed the pursuit limit");
    a.worldPosition = {9.009, 5};
    scout.hp = 0;
    check(decide().target == base, "Dead observer kept contributing sight");
    actor.worldPosition = {8, 6};
    a.worldPosition = {4, 6};
    actor.target = base;
    check(decide().target == base, "Base sight alone must not acquire a new enemy");
    actor.target = targetA;
    intent = decide();
    check(intent.target == targetA && intent.waitingForMove && intent.kind != ActionKind::Attack,
          "Own base should sustain pursuit without extending weapon range");
    a.worldPosition = {12, 6};
    check(combatDistance(cellPoint(state.bases[1].center), a.worldPosition) <= state.bases[1].range &&
              decide().target == base, "Enemy base sight must not sustain pursuit");
    a.worldPosition = {4, 6};
    state.bases[0].hp = 0;
    check(decide().target == base, "Destroyed base kept contributing sight");
    state.units.erase(a.id);
    check(decide().target == base, "Unit kept a missing target");
}

void checkRangeGeometry() {
    const AttackRange unit{{0, 0}, 2};
    const AttackRange base{{0, 0}, 2, BaseRadius};
    check(!unit.contains({2, 2}) && unit.contains({1.2, 1.6}), "Incorrect circular reach");
    check(base.contains({3, 1}) && base.contains({2.2, 2.6}) && !base.contains({3, 3}),
          "Range around a base must have straight sides and rounded corners");
    const Point projected = base.nearestInRange({4, 5});
    check(combatDistance(projected, {2.2, 2.6}) < 1e-9, "Incorrect diagonal base approach");
    const auto checkEntry = [&](const AttackRange &area, Point a, Point b, double expected) {
        const auto entry = area.firstEntry(a, b);
        check(entry && std::abs(*entry - expected) < 1e-8, "Incorrect first entry into range");
    };
    checkEntry(unit, {-4, 0}, {4, 0}, .25);
    checkEntry(unit, {-4, 2}, {4, 2}, .5);
    checkEntry(base, {4, 5}, {1, 1}, .6);
    checkEntry(base, {-5, .5}, {5, .5}, .2);
    check(!unit.firstEntry({-4, 2.01}, {4, 2.01}), "Near miss entered circular range");
    const auto demo = makeFiringDemo();
    BattleState state(demo.board());
    auto &observer =
        state.units.emplace(1, SoldierFactory::create(1, UnitKind::Archer, Team::Red, {6, 4}))
            .first->second;
    observer.worldPosition = {6.2, 4.1};
    Vision fog(demo.board());
    fog.refresh(state);
    for (int i = 0; i < demo.board().size(); ++i) {
        const Point p = cellPoint(demo.board().cell(i));
        const bool red = teamSeesPoint(state, Team::Red, p), blue = teamSeesPoint(state, Team::Blue, p);
        check(fog.visible(1, i) == red && fog.visible(2, i) == blue && fog.visible(0, i) == (red || blue),
              "View coverage disagrees with the teams' actual combat sight");
    }
    state.bases[1].hp = 0;
    fog.refresh(state);
    check(!fog.visible(0, cellPoint(state.bases[1].center)) && !fog.visible(2, cellPoint(state.bases[1].center)),
          "Destroyed base kept revealing terrain");
}

void checkSingleFiringPosition() {
    std::vector<int> terrain(16 * 16, 1);
    for (int x = 0; x < 16; ++x)
        terrain[8 * 16 + x] = 0;
    for (int x : {0, 1, 2, 12, 13, 14})
        for (int y : {7, 9})
            terrain[y * 16 + x] = 0;
    Chessboard board(16, 16, std::move(terrain),
                     {{{Team::Red, {1, 8}, {3, 8}}, {Team::Blue, {13, 8}, {11, 8}}}});
    auto mesh = buildNavigationMesh(board);
    BattleState state(board);
    state.units.emplace(1, SoldierFactory::create(1, UnitKind::SiegeGun, Team::Red, {8, 8}));
    auto &rear =
        state.units.emplace(2, SoldierFactory::create(2, UnitKind::SiegeGun, Team::Red, {6, 8}))
            .first->second;
    const auto advance = [&]() {
        ++state.tick;
        std::vector<Intent> orders;
        for (const auto &[id, u] : state.units)
            orders.push_back(AttackBehavior::combatIntent(state, u));
        advanceBattleMovement(board, state, orders, &mesh);
    };
    advance();
    check(!rear.nav.firingClaim && dot(rear.velocity, rear.velocity) == 0 &&
              std::string(rear.nav.status) == "waiting for firing position",
          "Rear gun claimed the only occupied firing position");
    state.units.erase(1);
    for (int t = 0; t < 30; ++t)
        advance();
    check(rear.nav.firingClaim && rear.worldPosition.x > 6,
          "Freed firing position was never reclaimed");
}
void checkRejoin(const Chessboard &board) {
    const auto mesh = buildNavigationMesh(board);
    BattleState state(board);
    auto unit =
        SoldierFactory::create(1, UnitKind::Infantry, Team::Red, board.placements()[0].spawn);
    Intent intent;
    intent.target = EntityRef::base(Team::Blue);
    intent.waitingForMove = true;
    navigateBattle(board, mesh, state, unit, intent);
    check(unit.nav.pulled, "Expected an initial battle corridor");
    unit.target = intent.target;
    const auto original = unit.nav.route;
    bool verified = false;
    for (double d : {-.35, .35, -.5, .5}) {
        auto moved = unit;
        Point delta = original.points[1] - original.points[0];
        double length = std::hypot(delta.x, delta.y);
        moved.worldPosition = original.points[0] + Point{-delta.y, delta.x} * (d / length);
        if (!clearsTerrain(board, moved.worldPosition, moved.worldPosition, SoldierRadius))
            continue;
        moved.nav.avoiding = true;
        moved.nav.stable = 5;
        state.tick = 35;
        navigateBattle(board, mesh, state, moved, intent);
        if (std::string(moved.nav.reason) != "rejoined corridor")
            continue;
        check(std::hypot(moved.nav.route.points.front().x - moved.worldPosition.x,
                         moved.nav.route.points.front().y - moved.worldPosition.y) < 1e-9,
              "Repaired path did not start at actual centre");
        check(moved.nav.channel.triangles == unit.nav.channel.triangles, "Repair changed corridor");
        verified = true;
        break;
    }
    check(verified, "Expected successful local repair after a sidestep");
}
} // namespace
int main(int argc, char **argv) {
    try {
        check(argc == 2, "Need assets");
        const auto dir = std::filesystem::u8path(argv[1]);
        const auto board = Chessboard::load(dir / "map.txt", dir / "base.txt");
        checkMesh(board);
        checkRangeGeometry();
        checkPursuit();
        checkRejoin(board);
        checkBattle(board);
        checkSiegeCornerRecovery(board);
        checkTraffic(board);
        checkFiringPositions();
        checkMovingFiringTarget();
        checkSingleFiringPosition();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
