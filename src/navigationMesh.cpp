#include "discGeometry.h"
#include "funnelLab.h"
#include <geos_c.h>
#include <memory>

namespace skirmish {
namespace {
struct GeomDelete {
    GEOSContextHandle_t ctx;
    void operator()(GEOSGeometry *g) const { GEOSGeom_destroy_r(ctx, g); }
};
using Geometry = std::unique_ptr<GEOSGeometry, GeomDelete>;
} // namespace

std::vector<MeshTriangle> buildNavigationMesh(const Chessboard &board) {
    std::unique_ptr<GEOSContextHandle_HS, decltype(&GEOS_finish_r)> context(GEOS_init_r(),
                                                                            GEOS_finish_r);
    auto ctx = context.get();
    if (!ctx)
        throw std::runtime_error("Cannot initialize navigation geometry");
    const auto own = [ctx](GEOSGeometry *g) {
        if (!g)
            throw std::runtime_error("Cannot construct battlefield navigation mesh");
        return Geometry(g, GeomDelete{ctx});
    };
    // A change of side at a corner-only contact splits the segment there too.
    std::vector<Geometry> lines;
    for (bool vertical : {false, true}) {
        const int extent = vertical ? board.rows() : board.columns();
        const int stripes = vertical ? board.columns() : board.rows();
        for (int k = 0; k <= stripes; ++k) {
            int start = 0, previous = 0;
            for (int i = 0; i <= extent; ++i) {
                const Cell here = vertical ? Cell{k, i} : Cell{i, k};
                const Cell beside = vertical ? Cell{k - 1, i} : Cell{i, k - 1};
                const int side =
                    i == extent ? 0 : int(board.walkable(here)) - int(board.walkable(beside));
                if (side == previous)
                    continue;
                if (previous) {
                    const double fixed = k - .5, a = start - .5, b = i - .5;
                    const std::array<double, 4> coords =
                        vertical ? std::array<double, 4>{fixed, a, fixed, b}
                                 : std::array<double, 4>{a, fixed, b, fixed};
                    auto seq = GEOSCoordSeq_copyFromBuffer_r(ctx, coords.data(), 2, 0, 0);
                    if (!seq)
                        throw std::runtime_error("Cannot allocate navigation edge");
                    lines.push_back(own(GEOSGeom_createLineString_r(ctx, seq)));
                }
                start = i;
                previous = side;
            }
        }
    }
    std::vector<const GEOSGeometry *> input;
    for (const auto &edge : lines)
        input.push_back(edge.get());
    if (input.empty())
        return {};
    auto regions = own(GEOSPolygonize_r(ctx, input.data(), static_cast<unsigned>(input.size())));
    std::vector<MeshTriangle> mesh;
    for (int i = 0; i < GEOSGetNumGeometries_r(ctx, regions.get()); ++i) {
        auto region = GEOSGetGeometryN_r(ctx, regions.get(), i);
        auto sample = own(GEOSPointOnSurface_r(ctx, region));
        Point p;
        if (!GEOSGeomGetX_r(ctx, sample.get(), &p.x) || !GEOSGeomGetY_r(ctx, sample.get(), &p.y))
            throw std::runtime_error("Invalid navigation region");
        if (!board.walkable(containingCell(p)))
            continue;
        auto triangles = own(GEOSConstrainedDelaunayTriangulation_r(ctx, region));
        for (int j = 0; j < GEOSGetNumGeometries_r(ctx, triangles.get()); ++j) {
            auto poly = GEOSGetGeometryN_r(ctx, triangles.get(), j);
            auto ring = GEOSGeom_getCoordSeq_r(ctx, GEOSGetExteriorRing_r(ctx, poly));
            MeshTriangle t;
            for (unsigned n = 0; n < 3; ++n)
                if (!GEOSCoordSeq_getXY_r(ctx, ring, n, &t[n].x, &t[n].y))
                    throw std::runtime_error("Invalid navigation triangle");
            if (cross(t[1] - t[0], t[2] - t[0]) < 0)
                std::swap(t[1], t[2]);
            mesh.push_back(t);
        }
    }
    return mesh;
}
} // namespace skirmish
