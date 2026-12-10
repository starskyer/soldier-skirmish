#pragma once
#include "model.h"

namespace skirmish {
Model makeCombatDemo(std::uint32_t seed = 1, bool anyAngle = true, bool predictCorridors = true, bool frontlineCombat = true);
Model makeFiringDemo(std::uint32_t seed = 1, bool anyAngle = true, bool predictCorridors = true, bool frontlineCombat = true);
} // namespace skirmish
