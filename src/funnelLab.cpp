#include "funnelLab.h"
#include "discGeometry.h"
#include "steering.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace skirmish {
namespace {
constexpr double Epsilon = 1e-9;
double side(Point a, Point b, Point p) {
    return cross(b - a, p - a);
}
bool same(Point a, Point b) {
    return dot(a - b, a - b) < Epsilon * Epsilon;
}

// Boundary lattice vertices are offset by half a cell from the cell centres.
std::vector<Point> floorOutline(const Chessboard &board) {
    const int width = board.columns() + 1;
    std::vector<int> next(width * (board.rows() + 1), -1);
    int edges = 0;
    for (int i = 0; i < board.size(); ++i) {
        Cell c = board.cell(i);
        if (!board.walkable(c))
            continue;
        int a = c.y * width + c.x;
        const auto edge = [&](Cell neighbor, int from, int to) {
            if (board.walkable(neighbor))
                return;
            if (next[from] >= 0)
                throw std::logic_error("Slalom boundary touches itself");
            next[from] = to;
            ++edges;
        };
        edge({c.x, c.y - 1}, a, a + 1);
        edge({c.x + 1, c.y}, a + 1, a + 1 + width);
        edge({c.x, c.y + 1}, a + 1 + width, a + width);
        edge({c.x - 1, c.y}, a + width, a);
    }
    auto first =
        std::find_if(next.begin(), next.end(), [](int v) { return v >= 0; }) - next.begin();
    std::vector<Point> outline;
    int at = static_cast<int>(first);
    for (int i = 0; i < edges; ++i) {
        if (i && at == first)
            throw std::logic_error("Slalom must have a single floor outline");
        const int after = next.at(at);
        if (next.at(after) - after != after - at)
            outline.push_back({double(after % width) - 0.5, double(after / width) - 0.5});
        at = after;
    }
    return outline;
}

bool contains(const MeshTriangle &t, Point p) {
    for (int i = 0; i < 3; ++i)
        if (side(t[i], t[(i + 1) % 3], p) < -Epsilon)
            return false;
    return true;
}
std::vector<MeshTriangle> triangulate(std::vector<Point> boundary) {
    std::vector<MeshTriangle> result;
    while (boundary.size() >= 3) {
        const auto n = boundary.size();
        for (std::size_t i = 0; i < n; ++i) {
            const auto prev = (i + n - 1) % n, next = (i + 1) % n;
            MeshTriangle ear{boundary[prev], boundary[i], boundary[next]};
            if (side(ear[0], ear[1], ear[2]) <= Epsilon)
                continue;
            bool empty = true;
            for (std::size_t j = 0; j < n; ++j)
                if (j != prev && j != i && j != next && contains(ear, boundary[j])) {
                    empty = false;
                    break;
                }
            if (!empty)
                continue;
            result.push_back(ear);
            boundary.erase(boundary.begin() + i);
            break;
        }
        if (boundary.size() == n)
            throw std::logic_error("Could not triangulate slalom outline");
    }
    return result;
}

// Clip the segment against three oriented half planes; retain a positive-length interval.
struct Visit {
    double begin, end;
    std::size_t id;
};
std::optional<Visit> clip(Point a, Point b, const MeshTriangle &t, std::size_t id) {
    Visit v{0, 1, id};
    for (int i = 0; i < 3; ++i) {
        const double s = side(t[i], t[(i + 1) % 3], a), e = side(t[i], t[(i + 1) % 3], b);
        if (s < -Epsilon && e < -Epsilon)
            return {};
        if (s < -Epsilon)
            v.begin = std::max(v.begin, s / (s - e));
        if (e < -Epsilon)
            v.end = std::min(v.end, s / (s - e));
    }
    if (v.end - v.begin <= Epsilon)
        return {};
    return v;
}
std::optional<ChannelPortal> portalBetween(const MeshTriangle &from, const MeshTriangle &to,
                                           Point p) {
    // For a CCW triangle its interior is left of each edge. As the guide exits
    // across the edge, the edge's end is on the traveller's left.
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (same(from[i], to[(j + 1) % 3]) && same(from[(i + 1) % 3], to[j]))
                return ChannelPortal{from[(i + 1) % 3], from[i], p};
    return {};
}
} // namespace

bool containsPoint(const MeshTriangle &triangle, Point p) {
    return contains(triangle, p);
}
std::optional<ChannelTraversal> tryTraceTriangles(const std::vector<MeshTriangle> &mesh,
                                                  const RoutePath &guide) {
    ChannelTraversal channel;
    for (std::size_t k = 1; k < guide.points.size(); ++k) {
        const Point a = guide.points[k - 1], b = guide.points[k];
        std::vector<Visit> visits;
        for (std::size_t id = 0; id < mesh.size(); ++id)
            if (auto visit = clip(a, b, mesh[id], id))
                visits.push_back(*visit);
        std::sort(visits.begin(), visits.end(), [](Visit x, Visit y) {
            return std::tie(x.begin, x.id) < std::tie(y.begin, y.id);
        });
        double covered = 0;
        for (auto visit : visits) {
            if (visit.end <= covered + Epsilon)
                continue;
            if (visit.begin > covered + Epsilon)
                return std::nullopt;
            if (channel.triangles.empty() || channel.triangles.back() != visit.id) {
                if (!channel.triangles.empty()) {
                    const auto portal = portalBetween(mesh[channel.triangles.back()],
                                                      mesh[visit.id], interpolate(a, b, covered));
                    if (!portal)
                        return std::nullopt;
                    channel.portals.push_back(*portal);
                }
                channel.triangles.push_back(visit.id);
            }
            covered = visit.end;
        }
        if (covered < 1 - Epsilon)
            return std::nullopt;
    }
    return channel;
}

ChannelTraversal traceTriangles(const std::vector<MeshTriangle> &mesh, const RoutePath &guide) {
    auto result = tryTraceTriangles(mesh, guide);
    if (!result)
        throw std::logic_error("Guide did not follow adjacent triangles");
    return std::move(*result);
}
FunnelChannel traceChannel(const Chessboard &board, const RoutePath &guide) {
    FunnelChannel channel;
    channel.mesh = triangulate(floorOutline(board));
    channel.guide = traceTriangles(channel.mesh, guide);
    return channel;
}

RoutePath runRadiusFunnel(const Chessboard &board, const FunnelChannel &channel, Point start,
                          Point goal, double radius, std::size_t firstPortal) {
    return runRadiusFunnel(board, channel.mesh, channel.guide, start, goal, radius, firstPortal);
}
RoutePath runRadiusFunnel(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                          const ChannelTraversal &guide, Point start, Point goal, double radius,
                          std::size_t firstPortal) {
    if (firstPortal >= guide.triangles.size() || radius < 0 ||
        !clearsTerrain(board, start, start, radius) || !clearsTerrain(board, goal, goal, radius))
        return {};
    if (!contains(mesh.at(guide.triangles[firstPortal]), start) ||
        !contains(mesh.at(guide.triangles.back()), goal))
        return {};
    struct Leg {
        CornerAnchor end;
        std::size_t door;
        Point direction;
    };
    std::vector<CornerAnchor> path{{start, 0}};
    std::optional<Leg> left, right;
    std::optional<std::size_t> lastCommitted;
    // Replay portals from a committed apex. Each leg bounds the admissible
    // headings by a tangent to its endpoint disc, rather than a ray to its centre.
    for (std::size_t i = firstPortal; i <= guide.portals.size(); ++i) {
        const bool last = i == guide.portals.size();
        auto apex = path.back();
        std::optional<Leg> commit;
        for (int turn : {-1, 1}) {
            auto &leg = turn < 0 ? right : left;
            const auto &opposite = turn < 0 ? left : right;
            const Point p = last ? goal : turn < 0 ? guide.portals[i].right : guide.portals[i].left;
            if (same(apex.centre, p) || (leg && same(leg->end.centre, p)))
                continue;
            CornerAnchor endpoint{p, last ? 0 : turn};
            auto tangent = cornerTangent(apex, endpoint, radius);
            if (!tangent)
                return {};
            const auto direction = tangent->to - tangent->from;
            if (leg && turn * cross(leg->direction, direction) > Epsilon)
                continue;
            if (opposite && turn * cross(opposite->direction, direction) < -Epsilon) {
                commit = opposite;
                break;
            }
            leg = Leg{endpoint, i, direction};
        }
        if (commit || last) {
            const CornerAnchor nextApex = commit ? commit->end : CornerAnchor{goal, 0};
            // Clearance discs can invalidate a previous cusp. Retain only
            // bends consistent with the supporting tangents on that side.
            while (path.size() > 1) {
                const auto prev = cornerTangent(path[path.size() - 2], path.back(), radius);
                const auto next = cornerTangent(path.back(), nextApex, radius);
                if (!prev || !next)
                    return {};
                if (path.back().turn * cross(prev->to - prev->from, next->to - next->from) >
                    Epsilon)
                    break;
                path.pop_back();
            }
            path.push_back(nextApex);
            if (!commit)
                break;
            if (lastCommitted && commit->door <= *lastCommitted)
                return {};
            lastCommitted = commit->door;
            i = commit->door;
            left.reset();
            right.reset();
        }
    }
    return buildCornerPath(board, path, radius).value_or(RoutePath{});
}
} // namespace skirmish
