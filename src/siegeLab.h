#pragma once
#include "battleState.h"
#include <random>

namespace skirmish {
// Two synchronized trials share terrain and timing. Only the right-hand archer may yield.
struct SiegeTrial {
    explicit SiegeTrial(const Chessboard &board);
    BattleState state;
    std::vector<Tick> arrowTicks;
    int meleeAttacks = 0;
    std::optional<Tick> firstMeleeRange, lastMelee, yielded;
    bool blocked = false;

  private:
    friend class SiegeLab;
    std::mt19937 conflicts{1};
    std::uint64_t draws = 0;
};

class SiegeLab {
  public:
    static constexpr Tick Duration = 12 * TicksPerSecond;
    static constexpr Tick Reinforcement = 5 * TicksPerSecond / 2;
    static constexpr UnitId Archer = 1, Infantry = 2;
    explicit SiegeLab(bool openFlank);
    void step();
    Tick tick() const { return hold_.state.tick; }
    const Chessboard &board() const { return board_; }
    const SiegeTrial &hold() const { return hold_; }
    const SiegeTrial &yield() const { return yield_; }
    Tick maxShotDelay() const;

  private:
    Chessboard board_;
    SiegeTrial hold_, yield_;
    void advance(SiegeTrial &trial, bool allowYield);
};
} // namespace skirmish
