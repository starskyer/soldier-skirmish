// Replay the normal combat AI. The only scenario order holds the defender in place.
#include "combat.h"
#include "discGeometry.h"
#include "model.h"
#include "steering.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>

using namespace skirmish;
namespace {
constexpr Cell Front{8, 5}, Rear{8, 6}, Guard{9, 5};
constexpr UnitId frontId = 1, rearId = 2, guardId = 3;

using Choice = FrontlineChoice;
enum class Phase { Ready, Direct, Approach, Unlock, Yield, Enter, Wait, Flank, Fighting, Clear };
using Path = std::vector<Point>;

Chessboard terrain() {
    constexpr int w = 17, h = 11;
    std::vector<int> cells(w * h, 1);
    auto open = [&](int x0, int y0, int x1, int y1) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                cells[y * w + x] = 0;
    };
    open(1, 6, 3, 8);
    open(13, 4, 15, 6);
    open(7, 5, 13, 5); // The dead end at (7,5) is a pocket beside the bend.
    open(3, 7, 8, 7);
    open(8, 5, 8, 9);
    open(8, 9, 10, 9);
    open(10, 5, 10, 9);
    return Chessboard(w, h, std::move(cells),
                      {{{Team::Red, {14, 5}, {12, 5}}, {Team::Blue, {2, 7}, {4, 7}}}});
}
Model trial(UnitKind front, UnitKind rear, int hp) {
    SimulationOptions o;
    o.revisedEngagement = false; // Replay the original frontline experiment.

    o.autoSpawn = false;
    o.baseAttacks = false;
    Model m(terrain(), o);
    m.deploy(front, Team::Blue, Front);
    m.deploy(rear, Team::Blue, Rear);
    m.deploy(UnitKind::Infantry, Team::Red, Guard, hp);
    m.start();
    return m;
}
void stay(Intent &order) {
    order.kind = ActionKind::Wait;
    order.waitingForMove = false;
    order.trafficAim.reset();
}
struct Replay {
    Model m;
    FrontlinePlan plan;
    Phase phase = Phase::Ready;

    int death = 0, frontFirst = 0, rearFirst = 0, shift = 0, parked = 0, depart = 0;

    std::vector<std::array<int, 10>> frames;
    Replay(UnitKind f, UnitKind r, int hp) : m(trial(f, r, hp)) {
        record();
        for (int t = 1; t <= 600 && (!death || t <= death + 45); ++t) {
            m.step([](const BattleState &, std::vector<Intent> &orders) {
                for (auto &a : orders)
                    if (a.actor == EntityRef::unit(guardId))
                        stay(a);
            });
            record();
        }
        if (!death)
            throw std::runtime_error("Guard encounter never concluded");
    }
    void record() {
        const auto &s = m.state();
        const auto &f = s.units.at(frontId), &r = s.units.at(rearId);
        const auto g = s.units.find(guardId);
        if (g == s.units.end() && !death)
            death = int(s.tick);
        if (death)
            phase = Phase::Clear;
        else if (r.frontline) {
            const auto &active = *r.frontline;
            if (!plan.decided)
                plan = active;
            switch (active.choice) {
            case Choice::Wait:
                phase = Phase::Wait;
                break;
            case Choice::Flank:
                phase = Phase::Flank;
                break;
            case Choice::Yield:
                if (active.parked && !parked)
                    parked = int(s.tick);
                phase = active.parked ? Phase::Enter
                        : combatDistance(f.previousPosition, f.worldPosition) > 1e-8
                            ? Phase::Yield
                            : Phase::Unlock;
                break;
            default:
                phase = Phase::Approach;
                break;
            }
        } else if (s.tick &&
                   combatDistance(r.worldPosition, cellPoint(Guard)) <= r.stats.attackRange + 1e-9)
            phase = plan.decided ? Phase::Fighting : Phase::Direct;
        else
            phase = Phase::Ready;
        const auto hit = [&](const Soldier &u) {
            return s.tick && u.nextAttack == s.tick + TicksPerSecond &&
                   (!death || death == int(s.tick));
        };
        const bool frontAttack = hit(f), rearAttack = hit(r);
        if (frontAttack && !frontFirst)
            frontFirst = int(s.tick);
        if (rearAttack && !rearFirst)
            rearFirst = int(s.tick);
        if (phase == Phase::Yield && !shift &&
            combatDistance(f.previousPosition, f.worldPosition) > 1e-6)
            shift = int(s.tick);
        if (phase == Phase::Flank && !depart &&
            combatDistance(r.previousPosition, r.worldPosition) > 1e-6)
            depart = int(s.tick);
        Point arrow{-1, -1};
        for (const auto &p : s.projectiles)
            if (p.shot.target == EntityRef::unit(guardId))
                arrow = p.position;
        auto q = [](double x) { return int(std::lround(x * 1000)); };
        frames.push_back({q(f.worldPosition.x), q(f.worldPosition.y), q(r.worldPosition.x),
                          q(r.worldPosition.y), g == s.units.end() ? 0 : g->second.hp, q(arrow.x),
                          q(arrow.y), frontAttack, rearAttack, int(phase)});
        const Point before = f.previousPosition - r.previousPosition,
                    after = f.worldPosition - r.worldPosition;
        if (pointSegment2({}, before, after) < 4 * SoldierRadius * SoldierRadius - 1e-8)
            throw std::runtime_error("Friendly bodies overlapped");
        if (g != s.units.end()) {
            const Point guard = g->second.worldPosition;
            if (combatDistance(guard, cellPoint(Guard)) > 1e-7 ||
                pointSegment2(guard, f.previousPosition, f.worldPosition) <
                    4 * SoldierRadius * SoldierRadius - 1e-8 ||
                pointSegment2(guard, r.previousPosition, r.worldPosition) <
                    4 * SoldierRadius * SoldierRadius - 1e-8)
                throw std::runtime_error("Invalid guard clearance");
        }
    }
};
void writePath(std::ostream &out, const Path &path) {
    out << '[';
    for (size_t i = 0; i < path.size(); ++i) {
        if (i)
            out << ',';
        out << '[' << path[i].x << ',' << path[i].y << ']';
    }
    out << ']';
}
void write(std::ostream &out, const Replay &r) {
    out << "{decided:" << r.plan.decided << ",choice:" << int(r.plan.choice)
        << ",clearIn:" << r.plan.clearIn << ",flankIn:" << r.plan.flankIn
        << ",frontFirst:" << r.frontFirst << ",rearFirst:" << r.rearFirst << ",shift:" << r.shift
        << ",parked:" << r.parked << ",depart:" << r.depart << ",death:" << r.death << ",helper:";
    writePath(out, r.plan.helper);
    out << ",route:";
    writePath(out, r.plan.rear);
    out << ",frames:[";
    bool first = true;
    for (const auto &frame : r.frames) {
        if (!first)
            out << ',';
        first = false;
        out << '[';
        for (size_t i = 0; i < frame.size(); ++i) {
            if (i)
                out << ',';
            out << frame[i];
        }
        out << ']';
    }
    out << "]}";
}
bool showsExpectedOutcome(const Replay &r, int group, int hp) {
    if (group == 0)
        return r.plan.choice == Choice::Direct && r.rearFirst == 1;
    if (group == 1)
        return r.plan.choice == Choice::Yield && r.shift > r.frontFirst && r.parked > r.shift &&
               r.rearFirst >= r.parked && r.rearFirst <= r.death;
    if (hp == 45)
        return r.plan.choice == Choice::Wait && !r.rearFirst;
    return r.plan.choice == Choice::Flank && r.depart && r.rearFirst > r.depart &&
           r.frames.at(r.rearFirst)[2] > Guard.x * 1000;
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected output JS path");
        std::ofstream out(argv[1]);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        const auto board = terrain();
        out << "window.frontlineLab={maxHP:" << SoldierFactory::stats(UnitKind::Infantry).maxHP
            << ",radius:" << SoldierRadius << ",guard:[" << Guard.x << ',' << Guard.y
            << "],ranges:[" << SoldierFactory::stats(UnitKind::Infantry).attackRange << ','
            << SoldierFactory::stats(UnitKind::Archer).attackRange << "],map:[";
        for (int y = 0; y < board.rows(); ++y) {
            if (y)
                out << ',';
            out << '"';
            for (int x = 0; x < board.columns(); ++x)
                out << (board.walkable({x, y}) ? '.' : '#');
            out << '"';
        }
        out << "],runs:[";
        bool first = true;
        for (int hp : {80, 45})
            for (int kind = 0; kind < 3; ++kind) {
                const Replay r(kind == 1 ? UnitKind::Archer : UnitKind::Infantry,
                               kind == 0 ? UnitKind::Archer : UnitKind::Infantry, hp);
                if (!showsExpectedOutcome(r, kind, hp))
                    throw std::runtime_error(
                        "Recorded encounter did not exercise the expected branch");
                std::cout << hp << " / " << kind << " choice " << int(r.plan.choice) << " shift "
                          << r.shift << " parked " << r.parked << " depart " << r.depart
                          << " rear first " << r.rearFirst << " killed " << r.death << " ETA "
                          << r.plan.clearIn << " vs " << r.plan.flankIn << '\n';
                if (!first)
                    out << ',';
                first = false;
                write(out, r);
            }
        out << "]};\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
