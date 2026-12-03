#pragma once
#include "simulationTypes.h"

namespace skirmish {
enum class ProjectileKind { Arrow, Shell, BaseBolt };
struct DamageEvent {
    EntityRef source, target;
    int amount = 0;
};
struct Shot {
    EntityRef source, target;
    Team team = Team::Red;
    ProjectileKind kind = ProjectileKind::Arrow;
    Point origin;
    int damage = 0;
};
struct Projectile {
    std::uint64_t id = 0;
    Shot shot;
    Point previousPosition, position;
    Tick firedAt = 0;
};
struct Corpse {
    UnitId id = 0;
    Team team = Team::Red;
    UnitKind kind = UnitKind::Infantry;
    Point position;
    Tick diedAt = 0, fadeAt = 0;
};
struct Impact {
    Point position;
    Team team = Team::Red;
    Tick tick = 0;
    bool corpse = false;
};
constexpr Tick CorpseHoldTicks = TicksPerSecond;
constexpr Tick CorpseFadeTicks = TicksPerSecond;
constexpr Tick ImpactTicks = 12;
} // namespace skirmish
