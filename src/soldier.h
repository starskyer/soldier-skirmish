#pragma once
#include "funnelLab.h"
#include "simulationTypes.h"
#include <memory>

namespace skirmish {
struct UnitStats {
    int maxHP, unitDamage, baseDamage, attackRange, moveSpeed, visionRange;
};
struct Motion {
    Cell from{}, to{};
    Tick begin = 0, end = 0;
};
struct TrafficPassage {
    EntityRef target;
    UnitId helper = 0; // Zero when the requester can get through alone.
    Point parking{};
    std::vector<Point> path;
    std::size_t next = 0;
    Tick expires = 0;
    bool parked = false;
};
enum class FrontlineChoice { Direct, Approach, Yield, Wait, Flank };
struct FrontlinePlan {
    FrontlineChoice choice = FrontlineChoice::Direct;
    std::vector<Point> helper, rear; // The helper parks before the requester starts its route.
    double clearIn = 0, flankIn = 0; // Seconds at the last wait/flank decision. Negative flank means unreachable.
    UnitId front = 0, enemy = 0;
    Point targetPosition{}, progressPosition{};
    Tick decided = 0, review = 0;
    std::size_t helperNext = 1, rearNext = 1;
    bool parked = false;
};
struct Soldier {
    UnitId id = 0;
    Team team = Team::Red;
    UnitKind kind = UnitKind::Infantry;
    Cell position{};
    UnitStats stats{};
    int hp = 0;
    Tick nextMove = 1, nextAttack = 1, waitingTicks = 0;
    Motion motion{};
    std::optional<EntityRef> target;
    // In battle, position is the cell containing the world-space centre.
    Point previousPosition{}, worldPosition{};
    Point preferred{}, velocity{};
    std::optional<Cell> waypoint{};
    Cell routeTargetCell{};
    struct Navigation {
        RoutePath route;
        ChannelTraversal channel;
        std::size_t next = 1, gate = 0;
        Tick retry = 0, progressTick = 0, plannedAt = 0;
        double progressRemaining = 0;
        bool pulled = false, avoiding = false, firingClaim = false;
        Tick firingRetry = 0;
        unsigned stable = 0;
        const char *reason = "spawn";
        const char *status = "ready";
    } nav{};
    std::optional<TrafficPassage> passage{};
    std::optional<FrontlinePlan> frontline{};
    struct PursuitWatch {
        UnitId target = 0;
        Point lastProgress{};
        Tick review = 0;
    } pursuit{};
    Tick frontlineRetry = 0;
    unsigned slowTicks = 0;
    unsigned stationaryTicks = 0;
    Tick passageRetry = 0;
    struct CorridorDecision {
        Tick review = 0, decided = 0;
        UnitId blocker = 0;
        bool waiting = false;
        double direct = 0, side = 0, delay = 0; // Seconds at the last decision.
        Cell gate{};
        Point lastProgress{};
        std::shared_ptr<const Chessboard> detour;
    } corridor{};
};
Point motionPosition(const Soldier &unit, Tick tick);
class SoldierFactory {
  public:
    static UnitStats stats(UnitKind kind);
    static Soldier create(UnitId id, UnitKind kind, Team team, Cell position, int hp = -1);
};
} // namespace skirmish
