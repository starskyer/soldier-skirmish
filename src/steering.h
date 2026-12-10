#pragma once
#include "chessboard.h"
#include "attackRange.h"

namespace skirmish {
constexpr double SoldierRadius = 0.34;
constexpr double SteeringMargin = 0.12;
struct SteeringBody {
    Point position, preferred, velocity;
    double radius, maxSpeed;
    std::optional<AttackRange> stopInRange{}; // Only supplied on the last clear leg to a firing position.
};
bool clearsTerrain(const Chessboard &board, Point from, Point to, double radius);
std::vector<Point> steerBodies(const std::vector<SteeringBody> &bodies,
                               const Chessboard *terrain = nullptr);
} // namespace skirmish
