#pragma once
#include "simulationTypes.h"
#include <algorithm>
#include <cmath>

namespace skirmish {
inline double dot(Point a, Point b) {
    return a.x * b.x + a.y * b.y;
}
inline double cross(Point a, Point b) {
    return a.x * b.y - a.y * b.x;
}

inline double pointSegment2(Point p, Point a, Point b) {
    const Point ab = b - a;
    const double length2 = dot(ab, ab);
    const double t = length2 > 0 ? std::clamp(dot(p - a, ab) / length2, 0.0, 1.0) : 0;
    const Point delta = p - (a + ab * t);
    return dot(delta, delta);
}

inline double segmentDistance2(Point a, Point b, Point c, Point d) {
    if (cross(b - a, c - a) * cross(b - a, d - a) < 0 &&
        cross(d - c, a - c) * cross(d - c, b - c) < 0)
        return 0;
    return std::min({pointSegment2(a, c, d), pointSegment2(b, c, d), pointSegment2(c, a, b),
                     pointSegment2(d, a, b)});
}

inline std::optional<double> segmentBoxEntry(Point from, Point to, Point centre, Point halfSize) {
    double first = 0, last = 1;
    const auto clip = [&](double start, double delta, double middle, double radius) {
        if (std::abs(delta) < 1e-12)
            return std::abs(start - middle) <= radius;
        double a = (middle - radius - start) / delta;
        double b = (middle + radius - start) / delta;
        if (a > b)
            std::swap(a, b);
        first = std::max(first, a);
        last = std::min(last, b);
        return first <= last;
    };
    if (clip(from.x, to.x - from.x, centre.x, halfSize.x) &&
        clip(from.y, to.y - from.y, centre.y, halfSize.y))
        return first;
    return std::nullopt;
}
inline std::optional<double> segmentSquareEntry(Point from, Point to, Point centre, double radius) {
    return segmentBoxEntry(from, to, centre, {radius, radius});
}

inline Cell containingCell(Point p) {
    return {static_cast<int>(std::floor(p.x + 0.5)), static_cast<int>(std::floor(p.y + 0.5))};
}
} // namespace skirmish
