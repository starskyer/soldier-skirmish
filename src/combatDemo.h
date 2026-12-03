#pragma once
#include "model.h"

namespace skirmish {
Model makeCombatDemo(std::uint32_t seed = 1, bool anyAngle = true);
Model makeFiringDemo(std::uint32_t seed = 1, bool anyAngle = true);
} // namespace skirmish
