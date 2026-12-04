#include "cells/core.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cells {

double dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }
double cross(const Vec2& a, const Vec2& b) { return a.x * b.y - a.y * b.x; }
double lengthSquared(const Vec2& v) { return dot(v, v); }
double length(const Vec2& v) { return std::sqrt(lengthSquared(v)); }
double distanceSquared(const Vec2& a, const Vec2& b) { return lengthSquared(a - b); }
double distance(const Vec2& a, const Vec2& b) { return std::sqrt(distanceSquared(a, b)); }

bool Rect::contains(const Vec2& p, double tolerance) const {
    return p.x >= minX() - tolerance && p.x <= maxX() + tolerance &&
           p.y >= minY() - tolerance && p.y <= maxY() + tolerance;
}

const Cell* Board::cell(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= cells.size()) {
        return nullptr;
    }
    return &cells[static_cast<std::size_t>(id)];
}

const Edge* Board::edge(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= edges.size()) {
        return nullptr;
    }
    return &edges[static_cast<std::size_t>(id)];
}

bool Cell::isEnclosed(const std::vector<unsigned char>& connected) const {
    if (polygonEdgeIds.size() == polygon.size()) {
        for (int edgeId : polygonEdgeIds) {
            if (edgeId >= 0 &&
                (static_cast<std::size_t>(edgeId) >= connected.size() ||
                 connected[static_cast<std::size_t>(edgeId)] == 0)) {
                return false;
            }
        }
        return true;
    }
    // Boards assembled by hand may only provide edgeIds: fall back to them.
    for (int edgeId : edgeIds) {
        if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= connected.size() ||
            connected[static_cast<std::size_t>(edgeId)] == 0) {
            return false;
        }
    }
    return true;
}

double polygonArea(const std::vector<Vec2>& polygon) {
    if (polygon.size() < 3) {
        return 0.0;
    }
    double twiceArea = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % polygon.size()];
        twiceArea += cross(a, b);
    }
    return twiceArea * 0.5;
}

Vec2 polygonCentroid(const std::vector<Vec2>& polygon) {
    if (polygon.empty()) {
        return {};
    }
    if (polygon.size() < 3) {
        Vec2 sum;
        for (const Vec2& p : polygon) {
            sum += p;
        }
        return sum / static_cast<double>(polygon.size());
    }

    double twiceArea = 0.0;
    Vec2 weighted;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % polygon.size()];
        const double w = cross(a, b);
        twiceArea += w;
        weighted += (a + b) * w;
    }
    if (std::abs(twiceArea) < 1e-12) {
        Vec2 sum;
        for (const Vec2& p : polygon) {
            sum += p;
        }
        return sum / static_cast<double>(polygon.size());
    }
    return weighted / (3.0 * twiceArea);
}

bool pointInPolygon(const Vec2& point, const std::vector<Vec2>& polygon) {
    if (polygon.size() < 3) {
        return false;
    }
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[j];
        const bool crosses = ((a.y > point.y) != (b.y > point.y)) &&
                             (point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x);
        if (crosses) {
            inside = !inside;
        }
    }
    return inside;
}

double squaredDistanceToSegment(const Vec2& point, const Vec2& a, const Vec2& b) {
    const Vec2 ab = b - a;
    const double len2 = lengthSquared(ab);
    if (len2 <= 1e-30) {
        return distanceSquared(point, a);
    }
    double t = dot(point - a, ab) / len2;
    t = std::clamp(t, 0.0, 1.0);
    return distanceSquared(point, a + ab * t);
}

} // namespace cells
