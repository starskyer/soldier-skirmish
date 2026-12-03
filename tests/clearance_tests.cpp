#include "movementLab.h"
#include <algorithm>
#include <cmath>
#include <iostream>
using namespace skirmish;

namespace {
void check(bool value, const char *why) {
    if (!value)
        throw std::runtime_error(why);
}

void inspectTick(const PassageTrial &trial) {
    const auto &p = trial.passage;
    check(p.clearsWalls(trial.previousArcher, trial.archer, Passage::Radius) &&
              p.clearsWalls(trial.previousInfantry, trial.infantry, Passage::Radius),
          "A moving body intersected a wall");
    const Point a = trial.previousInfantry - trial.previousArcher;
    const Point d = (trial.infantry - trial.archer) - a;
    const double d2 = d.x * d.x + d.y * d.y;
    const double u = d2 == 0 ? 0 : std::clamp(-(a.x * d.x + a.y * d.y) / d2, 0.0, 1.0);
    check(std::hypot(a.x + u * d.x, a.y + u * d.y) >= 2 * Passage::Radius - 1e-10,
          "Bodies overlapped between ticks");
    if (trial.phase == PassagePhase::Pass || trial.phase == PassagePhase::Arrived)
        check(p.opening(trial.archer) >= 2 * Passage::Radius,
              "Crossed before sufficient clearance");
}
void geometry() {
    Passage p{0.60};
    const Point a{1.70, 0.37}, b{2.25, -0.18};
    check(p.clearsWalls(a, a, Passage::Radius) && p.clearsWalls(b, b, Passage::Radius) &&
              !p.clearsWalls(a, b, Passage::Radius),
          "Swept body clipped the recess lip");
    for (int i = 0; i < 115; ++i) {
        const double x = (i + 0.17) * 0.04;
        for (int j = -15; j < 25; ++j) {
            const double y = (j + 0.23) * 0.04;
            bool visible = x >= Passage::Radius && x <= Passage::Length - Passage::Radius &&
                           y >= p.topAt(x, Passage::Radius) &&
                           y <= Passage::Width - Passage::Radius;
            check(visible == p.clearsWalls({x, y}, {x, y}, Passage::Radius),
                  "Centre-space mask disagrees with collision geometry");
        }
    }
}
void replay() {
    MovementLab model(MovementScene::Clearance);
    const auto &pair = *model.clearance();
    bool beganWhileYielding = false;
    while (!model.finished() && model.tick() < 900) {
        model.step();
        inspectTick(pair.shallow);
        inspectTick(pair.deep);
        beganWhileYielding |= pair.deep.phase == PassagePhase::Pass &&
                              pair.deep.archer.y != pair.deep.previousArcher.y;
    }
    check(model.finished() && pair.shallow.phase == PassagePhase::Blocked &&
              pair.deep.phase == PassagePhase::Arrived && beganWhileYielding,
          "Unexpected outcomes");
    check(std::abs(pair.shallow.passage.opening(pair.shallow.archer) - 0.50) < 1e-9 &&
              std::abs(pair.deep.passage.opening(pair.deep.archer) - 0.90) < 1e-9,
          "Incorrect final gap");
    const auto tick = model.tick();
    model.step();
    check(model.tick() == tick, "Completed comparison kept advancing");
    std::cout << "Final tick " << tick
              << ", shallow opening 0.50 (blocked), deep opening 0.90 (passed)\n";
    for (double depth : {0.37, 0.39}) {
        PassageTrial trial(depth);
        for (int i = 0; i < 900 && !trial.finished(); ++i) {
            trial.step();
            inspectTick(trial);
        }
        check(trial.phase == (depth < 0.38 ? PassagePhase::Blocked : PassagePhase::Arrived),
              "Depths either side of the geometric threshold must differ");
    }
}
} // namespace
int main() {
    try {
        geometry();
        replay();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
