#include "movementLab.h"
#include "steering.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
namespace {
constexpr double Dt = 1.0 / TicksPerSecond;
constexpr double ArrivalRadius = 0.04;
double dot(Point a, Point b) {
    return a.x * b.x + a.y * b.y;
}
double length(Point p) {
    return std::sqrt(dot(p, p));
}

Point goalVelocity(const Walker &walker) {
    if (walker.arrived())
        return {};
    const Point delta = walker.goal - walker.position;
    // Brake over the last part of the approach, independent of the render frame rate.
    return delta * std::min(3.0, walker.maxSpeed / length(delta));
}

} // namespace

bool Walker::arrived() const {
    const Point d = goal - position;
    return dot(d, d) <= ArrivalRadius * ArrivalRadius;
}

MovementLab::MovementLab(MovementScene scene, RouteMode mode) {
    const auto add = [&](Team team, Point start, Point goal, double speed = 2.4,
                         double radius = 0.34) {
        Walker walker{team, start, start, goal, {}, {}, radius, speed};
        walker.preferred = goalVelocity(walker);
        walkers_.push_back(walker);
    };
    switch (scene) {
    case MovementScene::Shared:
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 3; ++col) {
                // Two central files cross on approach to their individual stopping places.
                const int slotRow = row == 1 ? 2 : row == 2 ? 1 : row;
                add(Team::Red, {2.2 + col * 1.45, 1.4 + row * 2.4},
                    {19.3 + col * 1.75, 2.45 + slotRow * 1.70});
            }
        break;
    case MovementScene::Swap:
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 2; ++col) {
                const Point left{2.8 + col * 1.4, 3.2 + row * 1.8};
                const Point right{21.8 + col * 1.4, left.y};
                add(Team::Red, left, right);
                add(Team::Blue, right, left);
            }
        break;
    case MovementScene::HeadOn:
        add(Team::Red, {5, 5}, {21, 5});
        add(Team::Blue, {21, 5}, {5, 5});
        break;
    case MovementScene::Crossing:
        add(Team::Red, {8.8, 5}, {18.6, 5});
        add(Team::Blue, {13, 0.8}, {13, 9.2});
        break;
    case MovementScene::Overtake:
        add(Team::Red, {3, 5}, {23, 5}, 3.3);
        add(Team::Red, {7, 5}, {20, 5}, 1.2);
        break;
    case MovementScene::Stationary:
        add(Team::Red, {5, 5}, {21, 5});
        add(Team::Blue, {13, 5}, {13, 5}, 0, 0.55);
        break;
    case MovementScene::SiegeGate:
    case MovementScene::SiegeFlank:
        siege_.emplace(scene == MovementScene::SiegeFlank);
        break;
    case MovementScene::Clearance:
        clearance_.emplace();
        break;
    case MovementScene::Routes:
        routes_.emplace(mode);
        break;
    }
}

bool MovementLab::finished() const {
    if (routes_)
        return routes_->finished();
    if (clearance_)
        return clearance_->finished();
    if (siege_)
        return siege_->tick() >= SiegeLab::Duration;
    return std::all_of(walkers_.begin(), walkers_.end(), [](const Walker &w) {
        return w.arrived() && w.velocity.x == 0 && w.velocity.y == 0;
    });
}

void MovementLab::stepToNextTurn() {
    if (!routes_ || finished())
        return;
    if (routes_->rejoin) {
        const auto events = routes_->rejoin->marks.size();
        while (!finished() && routes_->rejoin->marks.size() == events)
            step();
        return;
    }
    const auto left = routes_->left.stopsReached, right = routes_->right.stopsReached;
    while (!finished() && routes_->left.stopsReached == left &&
           routes_->right.stopsReached == right)
        step();
}
void MovementLab::step() {
    if (routes_) {
        if (!routes_->finished()) {
            routes_->step();
            ++tick_;
        }
        return;
    }
    if (clearance_) {
        if (!clearance_->finished()) {
            clearance_->step();
            ++tick_;
        }
        return;
    }
    if (siege_) {
        siege_->step();
        return;
    }
    if (finished())
        return;
    for (auto &walker : walkers_)
        walker.preferred = goalVelocity(walker);
    std::vector<SteeringBody> bodies;
    bodies.reserve(walkers_.size());
    for (const auto &w : walkers_)
        bodies.push_back({w.position, w.preferred, w.velocity, w.radius, w.maxSpeed});
    const auto velocity = steerBodies(bodies);
    for (size_t i = 0; i < walkers_.size(); ++i) {
        auto &walker = walkers_[i];
        walker.previous = walker.position;
        walker.velocity = velocity[i];
        walker.position = walker.previous + walker.velocity * Dt;
    }
    ++tick_;
}
} // namespace skirmish
