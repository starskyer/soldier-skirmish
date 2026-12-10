// Emit paired 60 Hz replays for corridor-timing.html. Both trials run the battle Model.
#include "battleNavigation.h"
#include "combat.h"
#include "model.h"
#include "steering.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <string_view>

using namespace skirmish;
namespace {
constexpr Cell blueStart{2, 10}, redMouth{17, 10}, lookout{8, 8};
constexpr Point fork{5, 10}, sideMiddle{12, 13};
constexpr UnitId blue = 1, red = 2, infantry = 3;
constexpr Tick horizon = 22 * TicksPerSecond;
constexpr Tick blueRelease = 5 * TicksPerSecond / 2;
enum class Choice { Approach, Wait, Direct, Side };

Chessboard map() {
    constexpr int width = 27, height = 16;
    std::vector<int> walls(width * height, 1);
    auto open = [&](int x0, int y0, int x1, int y1) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                walls[y * width + x] = 0;
    };
    open(1, 10, 25, 10);
    open(5, 10, 5, 13);
    open(5, 13, 19, 13);
    open(19, 10, 19, 13);
    open(5, 1, 8, 10);
    open(17, 9, 25, 11);
    return Chessboard(width, height, std::move(walls),
                      {{{Team::Red, {24, 10}, {20, 10}}, {Team::Blue, {7, 2}, {6, 5}}}});
}
Model setup(bool scout) {
    SimulationOptions options;
    options.predictCorridors = false; // The reference arm uses the v0.2.0 planner.
    options.autoSpawn = false;
    options.baseAttacks = false;
    Model m(map(), options);
    m.deploy(UnitKind::SiegeGun, Team::Blue, blueStart);
    m.deploy(UnitKind::SiegeGun, Team::Red, redMouth);
    if (scout)
        m.deploy(UnitKind::Infantry, Team::Blue, lookout);
    m.start();
    return m;
}
void hold(Intent &order) {
    order.kind = ActionKind::Wait;
    order.waitingForMove = false;
    order.trafficAim.reset();
}
bool outsideMouth(Point p) {
    // The west turning bay is also clear when the red gun has turned north.
    return p.x < 8.5 - 2 * SoldierRadius || p.y < 9.5 - 2 * SoldierRadius;
}
double clearanceTime(const Soldier &gun) {
    Point at = gun.worldPosition;
    if (outsideMouth(at))
        return 0;
    double walked = 0;
    for (std::size_t i = gun.nav.next; i < gun.nav.route.points.size(); ++i) {
        const Point end = gun.nav.route.points[i];
        const double len = combatDistance(at, end);
        if (outsideMouth(end)) {
            double lo = 0, hi = 1;
            for (int j = 0; j < 20; ++j) {
                const double mid = (lo + hi) / 2;
                if (outsideMouth(interpolate(at, end, mid)))
                    hi = mid;
                else
                    lo = mid;
            }
            return (walked + hi * len) / gun.stats.moveSpeed;
        }
        walked += len;
        at = end;
    }
    // At departure the first production route may not have been built yet.
    return std::max(0., gun.worldPosition.x - (8.5 - 2 * SoldierRadius)) / gun.stats.moveSpeed;
}
struct Trial {
    Model model;
    Tick entry, firstChoice = 0, still = 0;
    bool predictive, scoutActive = false;
    Choice choice = Choice::Approach;
    double quotedWait = 0, direct = 0, side = 0;
    RoutePath detour, sidePreview;
    std::size_t next = 1;

    Trial(bool foot, Tick release, bool prediction)
        : model(setup(foot)), entry(release), predictive(prediction) {}
    void planBlue(const BattleState &s, Intent &order) {
        const auto &u = s.units.at(blue);
        const auto enemy = s.units.find(red);
        if (enemy != s.units.end() && s.tick > entry + 1 &&
            !outsideMouth(enemy->second.worldPosition) &&
            combatDistance(enemy->second.previousPosition, enemy->second.worldPosition) < .001)
            ++still;
        else
            still = 0;
        if (!order.waitingForMove || (!firstChoice && u.worldPosition.x < fork.x - 1e-6))
            return;
        if (!firstChoice) {
            firstChoice = s.tick;
            const auto &board = model.board();
            const AttackRange range{cellPoint(s.bases[teamIndex(Team::Red)].center),
                                    double(u.stats.attackRange), BaseRadius};
            auto normal = thetaPath(board, u.worldPosition, range, SoldierRadius);
            detour = thetaPointPath(board, u.worldPosition, sideMiddle, SoldierRadius, 40);
            auto tail = thetaPath(board, sideMiddle, range, SoldierRadius);
            if (normal.points.empty() || detour.points.empty() || tail.points.empty())
                throw std::logic_error("Missing corridor alternative");
            direct = normal.length / u.stats.moveSpeed;
            side = (detour.length + tail.length) / u.stats.moveSpeed;
            sidePreview = detour;
            for (const auto p : tail.points)
                sidePreview.append(p, false);
        }
        if (choice == Choice::Approach || choice == Choice::Wait) {
            double wait = 0;
            if (enemy != s.units.end() && s.tick > entry) {
                wait = clearanceTime(enemy->second);
                if (wait > 0 && still >= TicksPerSecond / 2)
                    wait = std::numeric_limits<double>::infinity();
            }
            if (s.tick == firstChoice)
                quotedWait = wait;
            if (wait + direct > side + 1e-8)
                choice = Choice::Side;
            else
                choice = wait > 0 ? Choice::Wait : Choice::Direct;
        }
        if (choice == Choice::Wait)
            hold(order);
        if (choice == Choice::Side && next < detour.points.size()) {
            while (next < detour.points.size() &&
                   combatDistance(u.worldPosition, detour.points[next]) < .075)
                ++next;
            if (next < detour.points.size())
                order.trafficAim = detour.points[next];
            // Once inside the bypass, ordinary battle navigation completes the approach.
        }
    }
    void step() {
        model.step([&](const BattleState &s, std::vector<Intent> &orders) {
            for (auto &order : orders) {
                if (order.actor.kind != EntityKind::Unit)
                    continue;
                const auto id = order.actor.id;
                if (id == infantry && order.target == EntityRef::unit(red))
                    scoutActive = true;
                if ((id == red && s.tick <= entry) || (id == blue && s.tick <= blueRelease) ||
                    (id == infantry && !scoutActive))
                    hold(order);
                else if (id == blue && predictive)
                    planBlue(s, order);
            }
        });
    }
};
int status(const Soldier &u) {
    const std::string_view s = u.nav.status;
    if (s == "waiting for traffic")
        return 1;
    if (s == "avoiding")
        return 2;
    if (s == "waiting for firing position")
        return 3;
    if (s == "no route / retry" || s == "no clear waypoint")
        return 4;
    if (s == "attacking" || s == "holding / cooldown")
        return 5;
    if (s == "passing")
        return 6;
    return 0;
}
void frame(std::ostream &out, const Trial &t) {
    const auto &s = t.model.state();
    for (const UnitId id : {blue, red, infantry}) {
        auto it = s.units.find(id);
        Point p = it == s.units.end() ? Point{-1, -1} : it->second.worldPosition;
        out << std::lround(p.x * 1000) << ' ' << std::lround(p.y * 1000) << ' ';
    }
    const auto &gun = s.units.at(blue);
    const auto enemy = s.units.find(red), foot = s.units.find(infantry);
    const bool pursuing = foot != s.units.end() && foot->second.target == EntityRef::unit(red);
    out << (enemy == s.units.end() ? 0 : enemy->second.hp) << ' ' << pursuing << ' ' << status(gun)
        << ' ' << static_cast<int>(t.choice) << ' ' << std::lround(gun.preferred.x * 1000) << ' '
        << std::lround(gun.preferred.y * 1000) << ' ';
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected output file");
        std::ofstream out(argv[1]);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        const auto board = map();
        for (int y = 0; y < board.rows(); ++y) {
            out << "map ";
            for (int x = 0; x < board.columns(); ++x) {
                const int base = board.baseAt({x, y});
                out << (base == 0 ? 'R' : base == 1 ? 'B' : board.walkable({x, y}) ? '.' : '#');
            }
            out << '\n';
        }
        for (int delay = 0; delay <= 60; ++delay)
            for (bool foot : {false, true}) {
                Trial a(foot, delay * 6, false), b(foot, delay * 6, true);
                std::optional<Model> reference;
                Tick policySplit = 0, motionSplit = 0;
                for (Tick i = 0; i <= horizon; ++i) {
                    if (i) {
                        // After the shared start orders expire, A must match an ordinary match.
                        if (!reference && i > std::max(a.entry, blueRelease) &&
                            (!foot || a.scoutActive))
                            reference.emplace(a.model);
                        a.step();
                        if (reference) {
                            reference->step();
                            if (reference->fingerprint() != a.model.fingerprint())
                                throw std::logic_error(
                                    "Baseline differs from ordinary Model::step");
                        }
                        b.step();
                    }
                    if (i && i == b.firstChoice) {
                        const auto &u = a.model.state().units.at(blue);
                        out << "plan " << u.previousPosition.x << ' ' << u.previousPosition.y;
                        for (size_t k = u.nav.next; k < u.nav.route.points.size(); ++k)
                            out << ' ' << u.nav.route.points[k].x << ' ' << u.nav.route.points[k].y;
                        out << "\nside";
                        for (Point p : b.sidePreview.points)
                            out << ' ' << p.x << ' ' << p.y;
                        out << '\n';
                    }
                    if (!policySplit && (b.choice == Choice::Side || b.choice == Choice::Wait))
                        policySplit = i;
                    const Point pa = a.model.state().units.at(blue).worldPosition;
                    const Point pb = b.model.state().units.at(blue).worldPosition;
                    if (!motionSplit && combatDistance(pa, pb) > 1e-8)
                        motionSplit = i;
                    if (!policySplit && a.model.fingerprint() != b.model.fingerprint())
                        throw std::logic_error("Trials diverged before the route decision");
                    frame(out, a);
                    frame(out, b);
                    out << '\n';
                }
                out << "case " << delay << ' ' << foot << ' ' << b.firstChoice << ' ' << policySplit
                    << ' ' << motionSplit << ' ' << b.direct << ' ' << b.side << ' '
                    << (std::isfinite(b.quotedWait) ? b.quotedWait : -1) << ' '
                    << a.model.state().tick << ' ' << b.model.state().tick << '\n';
            }
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
