#include "cells/core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

namespace cells {
namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;

struct Grid {
    double cellSize = 1.0;
    int columns = 0;
    int rows = 0;
    std::vector<int> value;

    Grid(double width, double height, double radius)
        : cellSize(radius / std::sqrt(2.0)),
          columns(std::max(1, static_cast<int>(std::ceil(width / cellSize)))),
          rows(std::max(1, static_cast<int>(std::ceil(height / cellSize)))),
          value(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), -1) {}

    int column(double x) const {
        return std::clamp(static_cast<int>(x / cellSize), 0, columns - 1);
    }
    int row(double y) const {
        return std::clamp(static_cast<int>(y / cellSize), 0, rows - 1);
    }
    int& at(int col, int rowIndex) {
        return value[static_cast<std::size_t>(rowIndex) * static_cast<std::size_t>(columns) +
                     static_cast<std::size_t>(col)];
    }
    int at(int col, int rowIndex) const {
        return value[static_cast<std::size_t>(rowIndex) * static_cast<std::size_t>(columns) +
                     static_cast<std::size_t>(col)];
    }
};

bool hasPointWithinRadius(const Grid& grid,
                          const std::vector<Vec2>& points,
                          const Vec2& candidate,
                          double radius) {
    const int col = grid.column(candidate.x);
    const int row = grid.row(candidate.y);
    const double radius2 = radius * radius;
    for (int dy = -2; dy <= 2; ++dy) {
        const int y = row + dy;
        if (y < 0 || y >= grid.rows) {
            continue;
        }
        for (int dx = -2; dx <= 2; ++dx) {
            const int x = col + dx;
            if (x < 0 || x >= grid.columns) {
                continue;
            }
            const int index = grid.at(x, y);
            if (index >= 0 && distanceSquared(points[static_cast<std::size_t>(index)], candidate) < radius2) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::vector<Vec2> poissonDiskSample(double width,
                                    double height,
                                    double minDistance,
                                    int attempts,
                                    std::uint64_t seed) {
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0.0 || height <= 0.0) {
        throw std::invalid_argument("Poisson disk: width and height must be finite and positive");
    }
    if (!std::isfinite(minDistance) || minDistance <= 0.0) {
        throw std::invalid_argument("Poisson disk: minDistance must be finite and positive");
    }
    if (attempts <= 0) {
        throw std::invalid_argument("Poisson disk: attempts must be positive");
    }
    const double cellSize = minDistance / std::sqrt(2.0);
    const double estimatedCells = std::ceil(width / cellSize) * std::ceil(height / cellSize);
    if (!std::isfinite(estimatedCells) || estimatedCells > 50000000.0) {
        throw std::invalid_argument("Poisson disk: sampling grid is too large; increase minDistance");
    }

    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> unit(0.0, 1.0);

    Grid grid(width, height, minDistance);
    std::vector<Vec2> points;
    std::vector<std::size_t> active;

    auto addPoint = [&](const Vec2& p) {
        const int index = static_cast<int>(points.size());
        points.push_back(p);
        active.push_back(points.size() - 1);
        grid.at(grid.column(p.x), grid.row(p.y)) = index;
    };

    addPoint({unit(rng) * width, unit(rng) * height});

    while (!active.empty()) {
        const std::size_t activeIndex = static_cast<std::size_t>(unit(rng) * static_cast<double>(active.size()));
        const Vec2 origin = points[active[activeIndex]];
        bool accepted = false;

        for (int i = 0; i < attempts; ++i) {
            const double angle = 2.0 * kPi * unit(rng);
            const double radius = minDistance * std::sqrt(1.0 + 3.0 * unit(rng));
            const Vec2 candidate{origin.x + std::cos(angle) * radius,
                                 origin.y + std::sin(angle) * radius};
            if (candidate.x < 0.0 || candidate.x > width || candidate.y < 0.0 || candidate.y > height) {
                continue;
            }
            if (hasPointWithinRadius(grid, points, candidate, minDistance)) {
                continue;
            }
            addPoint(candidate);
            accepted = true;
            break;
        }

        if (!accepted) {
            active[activeIndex] = active.back();
            active.pop_back();
        }
    }

    return points;
}

} // namespace cells
