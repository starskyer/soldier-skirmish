#pragma once
#include "frameClock.h"
#include "view.h"

namespace skirmish {
class Controller {
  public:
    Controller(Model &model, View &view) : model_(model), view_(view) {}
    void run(bool smokeTest = false, const std::filesystem::path &screenshot = {},
             int smokeTicks = 120, Tick seekYieldLimit = 0, bool pauseAfterFirstTick = false,
             Tick inspectTick = 0, UnitId inspectUnit = 0);

  private:
    Model &model_;
    View &view_;
    int vision_ = 0;
};
} // namespace skirmish
