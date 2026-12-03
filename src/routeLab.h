#pragma once
#include "rejoinLab.h"
#include "steering.h"

namespace skirmish {
enum class RouteMode { Grid, Corners, Large, Narrow, Funnel, Rejoin };
struct TrailFrame {
    Point position;
    std::size_t last;
    double distance;
};

struct RouteTrial {
    RouteTrial(RoutePath route, Point start, double radius);
    void step(const Chessboard &board);
    bool arrived() const { return !blocked && next == plan.points.size(); }
    bool finished() const { return blocked || arrived(); }
    TrailFrame frame(double alpha) const;
    RoutePath plan;
    std::vector<Point> trail;
    double radius, walkedLength = 0;
    std::size_t next = 1, stopsReached = 0, tickStart = 0;
    bool blocked = false;
};
struct RouteLab {
    static constexpr Cell Start{1, 8}, Goal{14, 1};
    explicit RouteLab(RouteMode mode = RouteMode::Grid);
    void step();
    bool finished() const {
        return rejoin ? rejoin->finished() : left.finished() && right.finished();
    }
    RouteMode mode;
    Chessboard board;
    RouteTrial left;
    std::optional<FunnelChannel> channel;
    RouteTrial right;
    std::optional<RejoinLab> rejoin;
    Point split{}, leftNext{}, rightNext{};
};
} // namespace skirmish
