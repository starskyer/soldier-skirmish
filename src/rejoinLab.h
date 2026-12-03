#pragma once
#include "funnelLab.h"
#include "steering.h"

namespace skirmish {
enum class AllyPhase { Approach, Hold, Leave };
enum class RejoinEvent {
    Start,
    AllyStopped,
    Avoiding,
    Wide,
    AllyLeaving,
    NewRoute,
    Resumed,
    Arrived
};
struct RejoinMark {
    RejoinEvent event;
    Tick tick;
    Point position;
};

struct RejoinLab {
    RejoinLab(const RoutePath &reference, double radius);
    void step(const Chessboard &board, const FunnelChannel &channel, const RoutePath &reference);
    bool finished() const { return arrived; }
    Tick tick = 0;
    SteeringBody soldier, ally;
    std::vector<Point> trail, allyTrail;
    RoutePath repaired;
    std::vector<RejoinMark> marks;
    AllyPhase allyPhase = AllyPhase::Approach;
    std::size_t gate = 0, repairGate = 0;
    double offset = 0, maxOffset = 0;
    bool arrived = false;

  private:
    std::size_t next = 1;
    Tick heldFrom = 0, adjustedTicks = 0, clearTicks = 0;
    bool encounter = false;
    void record(RejoinEvent e);
};
} // namespace skirmish
