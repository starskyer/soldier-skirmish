#include "cornerRoute.h"
#include "discGeometry.h"
#include "steering.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
namespace {
constexpr double Pi = 3.141592653589793;
constexpr double Skin = 0.00001; // Keep numerical round-off outside the physical wall.
double norm(Point p) {
    return std::hypot(p.x, p.y);
}
} // namespace

std::optional<CornerTangent> cornerTangent(CornerAnchor a, CornerAnchor b, double body) {
    const double radius = body + Skin;
    const Point gap = b.centre - a.centre;
    const double length = norm(gap);
    const double offset = (b.turn - a.turn) * radius;
    if (length < 1e-10 || std::abs(offset) >= length)
        return std::nullopt;
    const Point u = gap * (1 / length);
    const double sine = offset / length;
    const Point normal = u * sine + Point{-u.y, u.x} * std::sqrt(1 - sine * sine);
    return CornerTangent{a.centre - normal * (a.turn * radius),
                         b.centre - normal * (b.turn * radius)};
}

std::optional<RoutePath> buildCornerPath(const Chessboard &board,
                                         const std::vector<CornerAnchor> &anchors, double body) {
    const double radius = body + Skin;
    RoutePath path;
    path.append(anchors.front().centre, false);
    for (std::size_t i = 0; i + 1 < anchors.size(); ++i) {
        const auto edge = cornerTangent(anchors[i], anchors[i + 1], body);
        if (!edge)
            return std::nullopt;
        if (anchors[i].turn) {
            const Point centre = anchors[i].centre;
            const Point incoming = path.points.back() - centre, outgoing = edge->from - centre;
            const double angle = std::atan2(cross(incoming, outgoing), dot(incoming, outgoing));
            if (angle * anchors[i].turn < -1e-9 || std::abs(angle) > Pi / 2 + 1e-9)
                return std::nullopt;
            const double start = std::atan2(incoming.y, incoming.x);
            const int pieces =
                std::max(1, static_cast<int>(std::ceil(std::abs(angle) / (Pi / 30))));
            const double step = angle / pieces;
            // Intersections of adjacent supporting tangents form a circumscribed polyline.
            // A chord between points on the circle would pass inside the inflated wall.
            for (int k = 0; k < pieces; ++k) {
                const double middle = start + (k + 0.5) * step;
                path.append(centre + Point{std::cos(middle), std::sin(middle)} *
                                         (radius / std::cos(step / 2)),
                            false);
            }
            path.append(edge->from, true);
        }
        path.append(edge->to, true);
    }
    for (std::size_t i = 1; i < path.points.size(); ++i)
        if (!clearsTerrain(board, path.points[i - 1], path.points[i], body))
            return std::nullopt;
    return path;
}

namespace {
// Once both paths clear every solid tile, the winding of their closed loop around any tile
// centre tells whether the edit switched sides of that obstacle.
int crossings(const RoutePath &path, Point p) {
    int count = 0;
    for (std::size_t i = 1; i < path.points.size(); ++i) {
        const Point a = path.points[i - 1], b = path.points[i];
        const double side = cross(b - a, p - a);
        if (a.y <= p.y && b.y > p.y && side > 0)
            ++count;
        if (b.y <= p.y && a.y > p.y && side < 0)
            --count;
    }
    return count;
}

std::vector<Point> convexCorners(const Chessboard &board) {
    std::vector<Point> result;
    for (int y = 0; y + 1 < board.rows(); ++y)
        for (int x = 0; x + 1 < board.columns(); ++x) {
            int solid = 0;
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                    solid += !board.walkable({x + dx, y + dy});
            if (solid == 1)
                result.push_back({x + 0.5, y + 0.5});
        }
    return result;
}
} // namespace

void RoutePath::append(Point p, bool stop) {
    if (points.empty())
        points.push_back(p);
    else {
        const double segment = norm(p - points.back());
        if (segment > 1e-11) {
            length += segment;
            points.push_back(p);
        }
    }
    const auto index = points.size() - 1;
    if (stop && index && (stops.empty() || stops.back() != index))
        stops.push_back(index);
}
RoutePath gridPolyline(const std::vector<Cell> &route) {
    RoutePath result;
    for (auto p : route)
        result.append(cellPoint(p), true);
    return result;
}
RoutePath tightenCorners(const Chessboard &board, const RoutePath &guide, double radius) {
    if (guide.points.empty())
        return {};
    if (!clearsTerrain(board, guide.points.front(), guide.points.front(), radius))
        return {};
    for (std::size_t i = 1; i < guide.points.size(); ++i)
        if (!clearsTerrain(board, guide.points[i - 1], guide.points[i], radius))
            return {};
    std::vector<CornerAnchor> anchors;
    for (auto p : guide.points)
        anchors.push_back({p, 0});
    RoutePath best = guide;
    const auto corners = convexCorners(board);
    std::vector<std::pair<Point, int>> obstacleSides;
    for (int i = 0; i < board.size(); ++i) {
        const Cell cell = board.cell(i);
        if (!board.walkable(cell))
            obstacleSides.emplace_back(cellPoint(cell), crossings(guide, cellPoint(cell)));
    }
    for (std::size_t i = 1; i + 1 < anchors.size(); ++i) {
        const Point a = anchors[i - 1].centre, b = anchors[i].centre, c = anchors[i + 1].centre;
        const double bend = cross(b - a, c - b);
        if (std::abs(bend) < 1e-10)
            continue;
        CornerAnchor replacement = anchors[i];
        for (Point corner : corners) {
            // Only inspect exposed corners in this bend's neighbourhood.
            if (corner.x < std::min({a.x, b.x, c.x}) - radius ||
                corner.x > std::max({a.x, b.x, c.x}) + radius ||
                corner.y < std::min({a.y, b.y, c.y}) - radius ||
                corner.y > std::max({a.y, b.y, c.y}) + radius)
                continue;
            anchors[i] = {corner, bend > 0 ? 1 : -1};
            auto candidate = buildCornerPath(board, anchors, radius);
            if (!candidate || candidate->length >= best.length - 1e-8)
                continue;
            const bool sameSide =
                std::all_of(obstacleSides.begin(), obstacleSides.end(), [&](const auto &wall) {
                    return crossings(*candidate, wall.first) == wall.second;
                });
            if (sameSide) {
                replacement = anchors[i];
                best = std::move(*candidate);
            }
        }
        anchors[i] = replacement;
    }
    return best;
}
} // namespace skirmish
