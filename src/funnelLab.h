#pragma once
#include "cornerRoute.h"
#include <array>

namespace skirmish {
using MeshTriangle = std::array<Point, 3>;
struct ChannelPortal {
    Point left, right, crossing;
};
struct ChannelTraversal {
    std::vector<std::size_t> triangles;
    std::vector<ChannelPortal> portals;
};
struct FunnelChannel {
    std::vector<MeshTriangle> mesh;
    ChannelTraversal guide, pulled;
};
std::vector<MeshTriangle> buildNavigationMesh(const Chessboard &board);
bool containsPoint(const MeshTriangle &triangle, Point p);
std::optional<ChannelTraversal> tryTraceTriangles(const std::vector<MeshTriangle> &mesh,
                                                  const RoutePath &path);
ChannelTraversal traceTriangles(const std::vector<MeshTriangle> &mesh, const RoutePath &path);
RoutePath runRadiusFunnel(const Chessboard &board, const std::vector<MeshTriangle> &mesh,
                          const ChannelTraversal &guide, Point start, Point goal, double radius,
                          std::size_t firstPortal = 0);
// The slalom is one simple floor polygon. Triangulate its terrain outline and
// clip the actual guide against the mesh to recover its ordered shared edges.
FunnelChannel traceChannel(const Chessboard &board, const RoutePath &guide);
RoutePath runRadiusFunnel(const Chessboard &board, const FunnelChannel &channel, Point start,
                          Point goal, double radius, std::size_t firstPortal = 0);
} // namespace skirmish
