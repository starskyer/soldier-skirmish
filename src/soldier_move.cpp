#include "pathfinding.h"
#include <algorithm>
#include <queue>

namespace skirmish {
std::vector<Cell> gridRoute(const Chessboard &board, Cell origin,
                            const std::function<bool(Cell)> &goal,
                            const std::function<bool(Cell)> &passable) {
    const int start = board.index(origin);
    std::vector<int> parent(board.size(), -2);
    std::queue<int> frontier;
    parent[start] = -1;
    frontier.push(start);
    while (!frontier.empty()) {
        int current = frontier.front();
        frontier.pop();
        if (goal(board.cell(current))) {
            std::vector<Cell> route;
            for (; current != -1; current = parent[current])
                route.push_back(board.cell(current));
            std::reverse(route.begin(), route.end());
            return route;
        }
        for (Cell next : board.neighbors(board.cell(current))) {
            const int n = board.index(next);
            if (parent[n] == -2 && board.walkable(next) && passable(next)) {
                parent[n] = current;
                frontier.push(n);
            }
        }
    }
    return {};
}

std::optional<Cell> findNextStep(const Chessboard &board, const BattleState &state,
                                 const Soldier &unit, const std::function<bool(Cell)> &goal) {
    if (!board.walkable(unit.position) ||
        state.occupancy.size() != static_cast<std::size_t>(board.size()))
        throw std::invalid_argument("Invalid pathfinding snapshot");
    const auto route = gridRoute(board, unit.position, goal, [&](Cell p) {
        const auto id = state.occupancy[board.index(p)];
        return id == 0 || id == unit.id;
    });
    return route.size() < 2 ? std::nullopt : std::optional<Cell>(route[1]);
}
} // namespace skirmish
