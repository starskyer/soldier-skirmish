#pragma once
#include "clearanceLab.h"
#include "routeLab.h"
#include "siegeLab.h"
#include "simulationTypes.h"
#include <vector>

namespace skirmish {
enum class MovementScene {
    Shared,
    Swap,
    HeadOn,
    Crossing,
    Overtake,
    Stationary,
    SiegeGate,
    SiegeFlank,
    Clearance,
    Routes
};

struct Walker {
    Team team;
    Point position, previous, goal;
    Point preferred{}, velocity{};
    double radius, maxSpeed;
    bool arrived() const;
};

class MovementLab {
  public:
    explicit MovementLab(MovementScene scene, RouteMode mode = RouteMode::Grid);
    void step();
    Tick tick() const { return siege_ ? siege_->tick() : tick_; }
    const std::optional<SiegeLab> &siege() const { return siege_; }
    const std::optional<ClearanceLab> &clearance() const { return clearance_; }
    const std::optional<RouteLab> &routes() const { return routes_; }
    void stepToNextTurn();
    const std::vector<Walker> &walkers() const { return walkers_; }
    bool finished() const;

  private:
    std::vector<Walker> walkers_;
    std::optional<SiegeLab> siege_;
    std::optional<ClearanceLab> clearance_;
    std::optional<RouteLab> routes_;
    Tick tick_ = 0;
};
} // namespace skirmish
