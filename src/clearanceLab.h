#pragma once
#include "simulationTypes.h"
#include <array>

namespace skirmish {
// Horizontal corridor with one rectangular recess in the upper wall (y increases downwards).
struct Passage {
    static constexpr double Length = 4.6, Width = 1.0, Radius = 0.34;
    static constexpr double ArcherX = 2.35, LeftLip = 1.78, RightLip = 2.92;
    static constexpr Point Exit{4.05, 0.50};
    double depth;

    // Upper boundary of the floor accessible to a centre at this x; r=0 shows the physical floor.
    double topAt(double x, double r) const;
    bool clearsWalls(Point from, Point to, double r) const;
    double opening(Point bow) const { return Width - (bow.y + Radius); }
};

enum class PassagePhase { Approach, Yield, Blocked, Pass, Arrived };
struct PassageTrial {
    explicit PassageTrial(double depth);
    Passage passage;
    Point archer{Passage::ArcherX, 0.5}, previousArcher = archer;
    Point infantry{0.48, 0.5}, previousInfantry = infantry;
    PassagePhase phase = PassagePhase::Approach;
    std::array<Point, 3> route{};
    std::size_t nextWaypoint = 0;
    void step();
    bool finished() const;
};

struct ClearanceLab {
    PassageTrial shallow{0.20}, deep{0.60};
    void step();
    bool finished() const { return shallow.finished() && deep.finished(); }
};
} // namespace skirmish
