#pragma once
#include "turnResolver.h"
#include "vision.h"
#include <string>

namespace skirmish {
struct SimulationOptions {
    std::uint32_t seed = 1;
    bool autoSpawn = true;
    bool baseAttacks = true;
    Tick spawnPeriod = BASE_GENTIME * TicksPerSecond;
    bool anyAngle = true;
};
class Model {
  public:
    explicit Model(Chessboard board, SimulationOptions options = {});
    UnitId deploy(UnitKind kind, Team team, Cell position, int hp = -1);
    void start();
    void setNavigationBeforeStart(bool anyAngle);
    void togglePause();
    void stop();
    bool step();
    const Chessboard &board() const { return board_; }
    const BattleState &state() const { return state_; }
    const Vision &vision() const { return vision_; }
    std::uint32_t seed() const { return options_.seed; }
    bool anyAngle() const { return options_.anyAngle; }
    const std::vector<MeshTriangle> &navigationMesh() const { return mesh_; }
    void assertInvariants() const;
    std::string fingerprint() const;

  private:
    Chessboard board_;
    SimulationOptions options_;
    std::vector<MeshTriangle> mesh_;
    BattleState state_;
    Vision vision_;
    UnitId nextId_ = 1;
    std::uint64_t nextProjectileId_ = 1;
    std::mt19937 spawnRandom_, conflictRandom_;
    std::uint64_t spawnDraws_ = 0, conflictDraws_ = 0;
    UnitId insert(UnitKind kind, Team team, Cell position, int hp = -1);
};
} // namespace skirmish
