#pragma once
#include "chessboard.h"

namespace skirmish {
// Stops are meaningful turns or tangencies. Intermediate arc samples share a tick's travel budget.
struct RoutePath {
    std::vector<Point> points;
    std::vector<std::size_t> stops;
    double length = 0;
    void append(Point p, bool stop);
};
struct CornerAnchor {
    Point centre;
    int turn = 0; // signed bend about a convex wall corner, or zero for a free waypoint
};
struct CornerTangent {
    Point from, to;
};

std::optional<CornerTangent> cornerTangent(CornerAnchor a, CornerAnchor b, double body);
std::optional<RoutePath> buildCornerPath(const Chessboard &board,
                                         const std::vector<CornerAnchor> &anchors, double body);
RoutePath gridPolyline(const std::vector<Cell> &route);
RoutePath tightenCorners(const Chessboard &board, const RoutePath &guide, double radius);
} // namespace skirmish
