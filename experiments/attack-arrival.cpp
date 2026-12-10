// Branch full battle snapshots; the browser only plays the recorded C++ ticks.
#include "combat.h"
#include "discGeometry.h"
#include "model.h"
#include "steering.h"
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace skirmish;
namespace {
constexpr Tick BattleStart = 3000, CrossStart = 3370;
constexpr UnitId Runner = 12, Left = 16, Right = 18, Enemy = 19;
constexpr std::array<UnitId, 4> Actors{Runner, Left, Right, Enemy};
enum class Scene { Battle, Crossing, Brake };

void hold(Intent &a) {
    a.kind = ActionKind::Wait;
    a.waitingForMove = false;
    a.target.reset();
    a.trafficAim.reset();
}
void arrange(const BattleState &s, std::vector<Intent> &orders, Scene scene) {
    for (auto &a : orders) {
        if (a.actor.kind == EntityKind::Unit) {
            const auto &unit = s.units.at(a.actor.id);
            if (unit.id == Left || unit.id == Right) {
                if (s.tick > CrossStart)
                    continue; // From release onwards, these two get their ordinary combat orders.
                a.kind = ActionKind::Wait;
                a.waitingForMove = false;
                a.trafficAim = unit.id == Left ? Point{4.28, 6.42} : Point{4.92, 5.88};
                continue;
            }
            if (unit.id == Runner && s.tick > BattleStart + 100 && s.tick >= unit.nextMove) {
                hold(a);
                if (s.tick <= BattleStart + 360)
                    a.trafficAim = Point{2.82, 6.57};
                else if (s.tick <= CrossStart || scene == Scene::Crossing)
                    a.trafficAim = unit.worldPosition.y < 4.55 || s.tick > BattleStart + 430
                                       ? Point{5.06, 2.9}
                                       : Point{5.12, 4.35};
                continue;
            }
        }
        hold(a); // Keep the defender, bases and bystanders quiet in the controlled encounter.
    }
}

struct Observation {
    Point position;
    int hp;
    bool inRange, hit;
    std::optional<Point> slot;
};
using Frame = std::array<Observation, Actors.size()>;
struct Replay {
    std::vector<Frame> frames;
    std::array<Tick, 2> entry{}, firstHit{}, passedSlot{};
    double closestTransit = 100;
};

Replay record(Model m, Scene scene, bool arrival) {
    Replay replay;
    const Tick start = m.state().tick;
    if (arrival)
        m.setAttackArrivalAfter(start);
    const Point targetAtStart = m.state().units.at(Enemy).worldPosition;
    std::array<bool, 2> aimed{};
    while (true) {
        const auto &s = m.state();
        auto enemy = s.units.find(Enemy);
        Point target =
            enemy == s.units.end() ? s.corpses.at(Enemy).position : enemy->second.worldPosition;
        Frame frame{};
        for (size_t i = 0; i < Actors.size(); ++i) {
            const auto found = s.units.find(Actors[i]);
            auto &obs = frame[i];
            if (found == s.units.end()) {
                obs.position = replay.frames.back()[i].position;
                continue;
            }
            const auto &unit = found->second;
            obs.position = unit.worldPosition;
            obs.hp = unit.hp;
            if (i != 1 && i != 2)
                continue;
            const auto index = i - 1;
            obs.inRange = combatDistance(obs.position, target) <= unit.stats.attackRange + 1e-9;
            obs.hit = aimed[index] && unit.nextAttack == s.tick + TicksPerSecond;
            if (obs.inRange && !replay.entry[index])
                replay.entry[index] = s.tick;
            if (obs.hit && !replay.firstHit[index])
                replay.firstHit[index] = s.tick;
            if (unit.frontline && unit.frontline->choice != FrontlineChoice::Wait &&
                !unit.frontline->rear.empty() && unit.frontline->enemy == Enemy)
                obs.slot = unit.frontline->rear.back();
            else if (unit.nav.firingClaim && unit.target == EntityRef::unit(Enemy))
                obs.slot = unit.nav.route.points.back();
            if (scene != Scene::Battle && !replay.frames.empty()) {
                const auto &runner = s.units.at(Runner);
                replay.closestTransit = std::min(
                    replay.closestTransit,
                    std::sqrt(pointSegment2({}, unit.previousPosition - runner.previousPosition,
                                            unit.worldPosition - runner.worldPosition)));
            }
        }
        replay.frames.push_back(frame);
        if (enemy == s.units.end() || finished(s.status) || s.tick >= start + 215)
            break;
        if (scene != Scene::Battle && combatDistance(target, targetAtStart) > 1e-8)
            throw std::runtime_error("Controlled target moved");
        m.step([&](const auto &state, auto &orders) {
            if (scene != Scene::Battle)
                arrange(state, orders, scene);
            for (auto &a : orders) {
                if (a.actor == EntityRef::unit(Left) || a.actor == EntityRef::unit(Right))
                    aimed[a.actor.id == Left ? 0 : 1] =
                        a.kind == ActionKind::Attack && a.target == EntityRef::unit(Enemy);
            }
        });
    }
    if (scene == Scene::Crossing) {
        for (size_t i = 0; i < 2; ++i) {
            const auto slot =
                std::find_if(replay.frames.begin(), replay.frames.end(),
                             [&](const Frame &f) { return f[i + 1].slot.has_value(); });
            if (slot == replay.frames.end())
                continue;
            const Point at = *(*slot)[i + 1].slot;
            double nearest = SoldierRadius;
            for (auto frame = slot; frame != replay.frames.end(); ++frame) {
                const double d = combatDistance((*frame)[0].position, at);
                if (d < nearest) {
                    nearest = d;
                    replay.passedSlot[i] = start + static_cast<Tick>(frame - replay.frames.begin());
                }
            }
        }
    }
    return replay;
}
void write(std::ostream &out, const Replay &r) {
    out << "{\"entry\":[" << r.entry[0] << ',' << r.entry[1] << "],\"hit\":[" << r.firstHit[0]
        << ',' << r.firstHit[1] << "],\"pass\":[" << r.passedSlot[0] << ',' << r.passedSlot[1]
        << "],\"frames\":[";
    auto coord = [](double n) { return std::lround(n * 10000); };
    for (size_t t = 0; t < r.frames.size(); ++t) {
        if (t)
            out << ',';
        out << '[';
        for (size_t i = 0; i < Actors.size(); ++i) {
            if (i)
                out << ',';
            const auto &u = r.frames[t][i];
            out << '[' << coord(u.position.x) << ',' << coord(u.position.y) << ',' << u.hp << ','
                << int(u.inRange) + 2 * int(u.hit);
            if (u.slot)
                out << ',' << coord(u.slot->x) << ',' << coord(u.slot->y);
            out << ']';
        }
        out << ']';
    }
    out << "]}";
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 3)
            throw std::runtime_error("Expected asset directory and output JS file");
        const auto dir = std::filesystem::u8path(argv[1]);
        SimulationOptions options;
        options.seed = 85;
        options.revisedEngagement = false; // Both arms start with the original tick 3000 state.
        Model battle(Chessboard::load(dir / "map.txt", dir / "base.txt"), options);
        battle.start();
        while (battle.state().tick < BattleStart)
            if (!battle.step())
                throw std::runtime_error("Match ended before branching");
        Model staged = battle;
        while (staged.state().tick < CrossStart)
            if (!staged.step(
                    [](const auto &s, auto &orders) { arrange(s, orders, Scene::Crossing); }))
                throw std::runtime_error("Crossing setup did not finish");
        if (std::hypot(staged.state().units.at(Runner).velocity.x,
                       staged.state().units.at(Runner).velocity.y) < 2)
            throw std::runtime_error("Ally must already be moving when encounter starts");
        std::ostringstream data;
        data << "window.attackArrivalReplay={\"map\":[";
        for (int y = 0; y < battle.board().rows(); ++y) {
            if (y)
                data << ',';
            data << '"';
            for (int x = 0; x < battle.board().columns(); ++x)
                data << (battle.board().walkable({x, y}) ? '.' : '#');
            data << '"';
        }
        data << "],\"radius\":" << SoldierRadius
             << ",\"reach\":" << battle.state().units.at(Left).stats.attackRange << ",\"scenes\":[";
        std::array<Tick, 2> crossingHit{};
        for (auto scene : {Scene::Battle, Scene::Crossing, Scene::Brake}) {
            const auto &snapshot = scene == Scene::Battle ? battle : staged;
            auto old = record(snapshot, scene, false), revised = record(snapshot, scene, true);
            if (scene == Scene::Battle) {
                for (size_t i = 0; i < 2; ++i) {
                    if (old.frames.front()[i + 1].inRange || revised.entry[i] <= BattleStart ||
                        revised.firstHit[i] != revised.entry[i] + 1 ||
                        revised.firstHit[i] > BattleStart + 6 ||
                        (old.firstHit[i] && old.firstHit[i] <= revised.firstHit[i]))
                        throw std::runtime_error("Last-step battle regression");
                }
            } else {
                if (std::min(old.closestTransit, revised.closestTransit) < 2 * SoldierRadius - 1e-8)
                    throw std::runtime_error("Attacker overlapped the crossing ally");
                for (size_t i = 0; i < 2; ++i) {
                    if (!revised.firstHit[i] || !revised.entry[i] ||
                        (scene == Scene::Crossing &&
                         (!revised.passedSlot[i] || revised.entry[i] <= revised.passedSlot[i])) ||
                        (scene == Scene::Brake && revised.firstHit[i] >= crossingHit[i]))
                        throw std::runtime_error(
                            "Expected delayed but successful entry during crossing");
                }
                if (scene == Scene::Crossing)
                    crossingHit = revised.firstHit;
                data << ',';
            }
            std::cout << int(scene) << " first hits: old " << old.firstHit[0] << '/'
                      << old.firstHit[1] << ", new " << revised.firstHit[0] << '/'
                      << revised.firstHit[1] << ", new entries " << revised.entry[0] << '/'
                      << revised.entry[1] << ", closest runner " << revised.closestTransit << '\n';
            data << "{\"start\":" << snapshot.state().tick << ",\"runs\":[";
            write(data, old);
            data << ',';
            write(data, revised);
            data << "]}";
        }
        std::ofstream out(argv[2], std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << data.str() << "]};\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
