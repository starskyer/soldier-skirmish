#include "steering.h"
#include "discGeometry.h"
#include <array>

namespace skirmish {
namespace {
constexpr double Dt = 1.0 / TicksPerSecond;
constexpr double Horizon = 1.8;
double firstContact(Point offset, Point relativeVelocity, double radius) {
    const double approach = -dot(offset, relativeVelocity);
    if (approach <= 0)
        return Horizon;
    const double clearance = dot(offset, offset) - radius * radius;
    if (clearance <= 0)
        return 0;
    const double discriminant =
        approach * approach - dot(relativeVelocity, relativeVelocity) * clearance;
    if (discriminant < 0)
        return Horizon;
    // Earlier root of |offset + relativeVelocity*t| = radius.
    return std::min(Horizon, clearance / (approach + std::sqrt(discriminant)));
}

struct Direction {
    double cosine, sine;
};
const auto &directions() {
    static const auto table = [] {
        std::array<Direction, 32> result{};
        for (size_t i = 0; i < result.size(); ++i) {
            const double angle = i * 6.283185307179586 / result.size();
            result[i] = {std::cos(angle), std::sin(angle)};
        }
        return result;
    }();
    return table;
}

Point chooseVelocity(const SteeringBody &walker, const std::vector<SteeringBody> &snapshot,
                     const Chessboard *terrain) {
    const Point preferred = walker.preferred;
    if (preferred.x == 0 && preferred.y == 0)
        return {};
    // Only neighbours that could come within the padded bodies during the look-ahead.
    std::vector<const SteeringBody *> neighbours;
    for (const auto &other : snapshot) {
        const double reach = (walker.maxSpeed + other.maxSpeed) * Horizon + walker.radius +
                             other.radius + SteeringMargin;
        const Point delta = other.position - walker.position;
        if (&other != &walker && dot(delta, delta) <= reach * reach)
            neighbours.push_back(&other);
    }
    const auto allowed = [&](Point v) {
        return !terrain ||
               clearsTerrain(*terrain, walker.position, walker.position + v * Dt, walker.radius);
    };
    if (neighbours.empty() && !walker.stopInRange && allowed(preferred))
        return preferred;
    const auto score = [&](Point candidate, double stopAfter = Horizon) {
        double contact = Horizon;
        for (const SteeringBody *other : neighbours) {
            const Point offset = walker.position - other->position;
            const Point relative = candidate - other->velocity;
            const double gap = walker.radius + other->radius + SteeringMargin;
            double hit = firstContact(offset, relative, gap);
            if (stopAfter < Horizon && hit >= stopAfter) {
                // We stop at the firing position; the neighbour keeps its observed velocity.
                hit = stopAfter + firstContact(offset + relative * stopAfter,
                                              other->velocity * -1., gap);
            }
            contact = std::min(contact, hit);
        }
        const double risk = 1.0 - contact / Horizon;
        const Point deviation = candidate - preferred;
        const Point turn = candidate - walker.velocity;
        return (dot(deviation, deviation) + 0.06 * dot(turn, turn)) /
                   (walker.maxSpeed * walker.maxSpeed) +
               8.0 * risk * risk;
    };
    Point best{};
    double bestScore = score(best);
    for (auto dir : directions()) {
        const Point heading{preferred.x * dir.cosine - preferred.y * dir.sine,
                            preferred.x * dir.sine + preferred.y * dir.cosine};
        for (double fraction : {1.0, 0.65, 0.30}) {
            Point candidate = heading * fraction;
            double stopAfter = Horizon;
            if (walker.stopInRange) {
                const auto entry = walker.stopInRange->firstEntry(
                    walker.position, walker.position + candidate * Horizon);
                if (entry) {
                    const double travel = *entry * Horizon;
                    const Point stop = walker.position + candidate * travel;
                    if (!terrain || clearsTerrain(*terrain, walker.position, stop, walker.radius)) {
                        // The discrete movement step must execute the same trajectory we score.
                        if (travel < Dt)
                            candidate = candidate * (travel / Dt);
                        stopAfter = std::max(travel, Dt);
                    }
                }
            }
            // In a mirror-symmetric encounter both walkers favour their own right.
            const double cost = score(candidate, stopAfter) + 0.018 * std::max(0.0, -dir.sine);
            if (cost < bestScore && allowed(candidate)) {
                best = candidate;
                bestScore = cost;
            }
        }
    }
    return best;
}

void protectBodies(const std::vector<SteeringBody> &walkers, std::vector<Point> &velocity) {
    // Predicted neighbour velocities can differ from their final choices. Test the whole
    // tick after everyone has chosen. Stopping a pair may put a follower in conflict.
    std::vector<bool> stop(walkers.size());
    while (true) {
        std::fill(stop.begin(), stop.end(), false);
        bool changed = false;
        for (size_t i = 0; i < walkers.size(); ++i) {
            for (size_t j = i + 1; j < walkers.size(); ++j) {
                const Point offset = walkers[i].position - walkers[j].position;
                const Point relative = velocity[i] - velocity[j];
                const double speed2 = dot(relative, relative);
                if (speed2 == 0)
                    continue;
                const double t = std::clamp(-dot(offset, relative) / speed2, 0.0, Dt);
                const Point closest = offset + relative * t;
                const double radius = walkers[i].radius + walkers[j].radius;
                if (dot(closest, closest) < radius * radius) {
                    stop[i] = stop[j] = true;
                    changed = true;
                }
            }
        }
        if (!changed)
            return;
        for (size_t i = 0; i < walkers.size(); ++i)
            if (stop[i])
                velocity[i] = {};
    }
}
} // namespace

bool clearsTerrain(const Chessboard &board, Point from, Point to, double radius) {
    const int x0 = static_cast<int>(std::floor(std::min(from.x, to.x) - radius + 0.5));
    const int x1 = static_cast<int>(std::floor(std::max(from.x, to.x) + radius + 0.5));
    const int y0 = static_cast<int>(std::floor(std::min(from.y, to.y) - radius + 0.5));
    const int y1 = static_cast<int>(std::floor(std::max(from.y, to.y) + radius + 0.5));
    if (std::min(from.x, to.x) - radius < -0.5 || std::min(from.y, to.y) - radius < -0.5 ||
        std::max(from.x, to.x) + radius > board.columns() - 0.5 ||
        std::max(from.y, to.y) + radius > board.rows() - 0.5)
        return false;
    for (int y = std::max(0, y0); y <= std::min(board.rows() - 1, y1); ++y)
        for (int x = std::max(0, x0); x <= std::min(board.columns() - 1, x1); ++x) {
            if (board.walkable({x, y}))
                continue;
            if (containingCell(from) == Cell{x, y} || containingCell(to) == Cell{x, y})
                return false;
            const Point a{x - 0.5, y - 0.5}, b{x + 0.5, y - 0.5}, c{x + 0.5, y + 0.5},
                d{x - 0.5, y + 0.5};
            const double r2 = radius * radius;
            if (segmentDistance2(from, to, a, b) < r2 || segmentDistance2(from, to, b, c) < r2 ||
                segmentDistance2(from, to, c, d) < r2 || segmentDistance2(from, to, d, a) < r2)
                return false;
        }
    return true;
}

std::vector<Point> steerBodies(const std::vector<SteeringBody> &bodies, const Chessboard *terrain) {
    std::vector<Point> velocity;
    velocity.reserve(bodies.size());
    for (const auto &body : bodies)
        velocity.push_back(chooseVelocity(body, bodies, terrain));
    protectBodies(bodies, velocity);
    return velocity;
}
} // namespace skirmish
