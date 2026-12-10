#include "cells/core.hpp"

#include <CDT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cells {
namespace {

constexpr double kEps = 1e-12;

struct TaggedVertex {
    Vec2 point;
    int edgeTag = -1; // bisector owner (site index), or -1 for a rectangle wall
};

using TaggedPolygon = std::vector<TaggedVertex>;

double coordinateTolerance(const Rect& rect) {
    return 1e-7 * std::max({1.0, rect.width, rect.height});
}

Vec2 triangleCircumcenter(const Vec2& a, const Vec2& b, const Vec2& c, double* radiusOut) {
    const double d = 2.0 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < 1e-24) {
        if (radiusOut) {
            *radiusOut = std::numeric_limits<double>::infinity();
        }
        return {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    }
    const double a2 = a.x * a.x + a.y * a.y;
    const double b2 = b.x * b.x + b.y * b.y;
    const double c2 = c.x * c.x + c.y * c.y;
    Vec2 center;
    center.x = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
    center.y = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
    if (radiusOut) {
        *radiusOut = distance(center, a);
    }
    return center;
}

void snapToRectangle(Vec2& p, const Rect& rect, double tolerance) {
    if (std::abs(p.x - rect.minX()) <= tolerance) {
        p.x = rect.minX();
    } else if (std::abs(p.x - rect.maxX()) <= tolerance) {
        p.x = rect.maxX();
    }
    if (std::abs(p.y - rect.minY()) <= tolerance) {
        p.y = rect.minY();
    } else if (std::abs(p.y - rect.maxY()) <= tolerance) {
        p.y = rect.maxY();
    }
}

double signedPolygonArea(const TaggedPolygon& polygon) {
    if (polygon.size() < 3) {
        return 0.0;
    }
    double twiceArea = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        twiceArea += cross(polygon[i].point, polygon[(i + 1) % polygon.size()].point);
    }
    return twiceArea * 0.5;
}

// Clips a convex polygon against the half-plane of points closer to keepSite
// than to otherSite. Edges created along the cut are tagged with otherSite,
// which makes the final edge classification exact and tolerance-independent.
TaggedPolygon clipByBisector(const TaggedPolygon& polygon,
                             const Vec2& keepSite,
                             const Vec2& otherSite,
                             int otherSiteIndex,
                             double tolerance) {
    if (polygon.empty()) {
        return {};
    }
    const Vec2 normal = otherSite - keepSite;
    const Vec2 midpoint = (keepSite + otherSite) * 0.5;
    auto signedDistance = [&](const Vec2& p) { return dot(p - midpoint, normal); };

    TaggedPolygon output;
    output.reserve(polygon.size() + 1);
    auto append = [&](const TaggedVertex& vertex) {
        if (!output.empty() &&
            distanceSquared(output.back().point, vertex.point) <= tolerance * tolerance) {
            output.back().edgeTag = vertex.edgeTag;
        } else {
            output.push_back(vertex);
        }
    };

    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const TaggedVertex& current = polygon[i];
        const TaggedVertex& next = polygon[(i + 1) % polygon.size()];
        const double fc = signedDistance(current.point);
        const double fn = signedDistance(next.point);
        const bool currentInside = fc <= tolerance;
        const bool nextInside = fn <= tolerance;

        if (currentInside) {
            append(current);
        }
        if (currentInside != nextInside) {
            const double denominator = fc - fn;
            if (std::abs(denominator) > kEps) {
                const double t = std::clamp(fc / denominator, 0.0, 1.0);
                const int tag = currentInside ? otherSiteIndex : current.edgeTag;
                append(TaggedVertex{current.point + (next.point - current.point) * t, tag});
            }
        }
    }
    return output;
}

void cleanPolygon(TaggedPolygon& polygon, const Rect& rect, double tolerance) {
    if (polygon.empty()) {
        return;
    }
    for (TaggedVertex& vertex : polygon) {
        snapToRectangle(vertex.point, rect, tolerance);
    }

    // Remove zero-length edges. The surviving vertex keeps the outgoing tag.
    bool changed = true;
    while (changed && polygon.size() > 1) {
        changed = false;
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const std::size_t next = (i + 1) % polygon.size();
            if (distanceSquared(polygon[i].point, polygon[next].point) > tolerance * tolerance) {
                continue;
            }
            if (next == 0) {
                polygon.pop_back();
            } else {
                polygon[i].edgeTag = polygon[next].edgeTag;
                polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(next));
            }
            changed = true;
            break;
        }
    }

    // Remove a vertex only when it is exactly between two collinear edges of
    // the same Voronoi boundary. Keeping a 180-degree vertex with two different
    // tags would otherwise split one game edge into two.
    changed = true;
    while (changed && polygon.size() > 3) {
        changed = false;
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const std::size_t prev = (i + polygon.size() - 1) % polygon.size();
            const std::size_t next = (i + 1) % polygon.size();
            const Vec2 a = polygon[prev].point;
            const Vec2 b = polygon[i].point;
            const Vec2 c = polygon[next].point;
            if (polygon[prev].edgeTag != polygon[i].edgeTag) {
                continue;
            }
            const Vec2 ac = c - a;
            const double base = length(ac);
            if (base <= tolerance) {
                continue;
            }
            const double distanceToLine = std::abs(cross(ac, b - a)) / base;
            if (distanceToLine <= tolerance) {
                polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }

    if (polygon.size() >= 3 && signedPolygonArea(polygon) < 0.0) {
        TaggedPolygon reversed;
        reversed.reserve(polygon.size());
        const std::size_t count = polygon.size();
        for (std::size_t i = 0; i < count; ++i) {
            TaggedVertex vertex;
            vertex.point = polygon[count - 1 - i].point;
            vertex.edgeTag = polygon[(count + count - 2 - i) % count].edgeTag;
            reversed.push_back(vertex);
        }
        polygon.swap(reversed);
    }
}

TaggedPolygon makeRectanglePolygon(const Rect& rect) {
    return {{{rect.minX(), rect.minY()}, -1},
            {{rect.maxX(), rect.minY()}, -1},
            {{rect.maxX(), rect.maxY()}, -1},
            {{rect.minX(), rect.maxY()}, -1}};
}

void addNeighbor(std::vector<std::vector<int>>& neighbors, int a, int b) {
    auto& list = neighbors[static_cast<std::size_t>(a)];
    if (std::find(list.begin(), list.end(), b) == list.end()) {
        list.push_back(b);
    }
}

void finishCellEdges(Board& board, const std::vector<std::vector<int>>& edgeTags) {
    std::unordered_map<std::uint64_t, int> edgeByPair;
    edgeByPair.reserve(board.sites.size() * 4);

    auto pairKey = [](int a, int b) -> std::uint64_t {
        const std::uint32_t lo = static_cast<std::uint32_t>(std::min(a, b));
        const std::uint32_t hi = static_cast<std::uint32_t>(std::max(a, b));
        return (static_cast<std::uint64_t>(lo) << 32) | hi;
    };

    for (Cell& cell : board.cells) {
        const std::size_t count = cell.polygon.size();
        const std::vector<int>& tags = edgeTags[static_cast<std::size_t>(cell.id)];
        if (tags.size() != count) {
            throw std::runtime_error("Voronoi edge tagging is inconsistent");
        }
        cell.polygonEdgeIds.assign(count, -1);
        for (std::size_t i = 0; i < count; ++i) {
            const int other = tags[i];
            if (other < 0) {
                ++cell.borderEdgeCount;
                continue;
            }
            if (other == cell.siteIndex ||
                static_cast<std::size_t>(other) >= board.cells.size()) {
                throw std::runtime_error("Voronoi edge has an invalid bisector tag");
            }
            const std::uint64_t key = pairKey(cell.siteIndex, other);
            auto found = edgeByPair.find(key);
            if (found == edgeByPair.end()) {
                Edge edge;
                edge.id = static_cast<int>(board.edges.size());
                edge.a = cell.polygon[i];
                edge.b = cell.polygon[(i + 1) % count];
                edge.cellA = cell.id;
                edge.cellB = other;
                board.edges.push_back(edge);
                edgeByPair.emplace(key, edge.id);
                cell.edgeIds.push_back(edge.id);
                cell.polygonEdgeIds[i] = edge.id;
            } else {
                const int edgeId = found->second;
                Edge& edge = board.edges[static_cast<std::size_t>(edgeId)];
                if (edge.cellA != cell.id && edge.cellB != cell.id) {
                    if (edge.cellB < 0) {
                        edge.cellB = cell.id;
                    } else {
                        throw std::runtime_error("Voronoi edge belongs to more than two cells");
                    }
                }
                if (std::find(cell.edgeIds.begin(), cell.edgeIds.end(), edgeId) == cell.edgeIds.end()) {
                    cell.edgeIds.push_back(edgeId);
                }
                cell.polygonEdgeIds[i] = edgeId;
            }
        }
    }

    // The two independently clipped cells should agree exactly. Keep the
    // incidence symmetric as a defensive measure against last-bit differences.
    for (const Edge& edge : board.edges) {
        if (edge.cellA < 0 || edge.cellB < 0 || edge.cellA == edge.cellB) {
            throw std::runtime_error("Voronoi edge does not have two incident cells");
        }
        Cell& cellA = board.cells[static_cast<std::size_t>(edge.cellA)];
        Cell& cellB = board.cells[static_cast<std::size_t>(edge.cellB)];
        if (std::find(cellA.edgeIds.begin(), cellA.edgeIds.end(), edge.id) == cellA.edgeIds.end()) {
            cellA.edgeIds.push_back(edge.id);
        }
        if (std::find(cellB.edgeIds.begin(), cellB.edgeIds.end(), edge.id) == cellB.edgeIds.end()) {
            cellB.edgeIds.push_back(edge.id);
        }
    }

    for (const Cell& cell : board.cells) {
        if (cell.borderEdgeCount + static_cast<int>(cell.edgeIds.size()) !=
            static_cast<int>(cell.polygon.size())) {
            throw std::runtime_error("Voronoi cell has unclassified boundary edges");
        }
    }
}

// Some playable edges must not be played: they are marked as connected from
// the start and become walls. Both incident cells keep the boundary segment
// (drawn by their polygon) but no longer need it to be connected.
//
// 1. Near-collinear site triples produce sliver Voronoi edges that are a
//    fraction of a pixel long. A human can neither see nor aim at them, yet the
//    rules required them to be connected, so the cell they belong to could look
//    fully enclosed and still never be scored.
// 2. A cell with a single playable edge left is closed by one move, which would
//    hand its score to the first player before the game has really started. This
//    happens mostly in the corners, where two walls are already there and the
//    slivers of rule 1 leave one edge. That last edge is marked as connected
//    too. The cell is then enclosed by walls alone, closed from the start, and
//    worth nothing to either player.
//
// Marking an edge takes one playable edge away from both of its cells, so rule 2
// can apply to the cell on the other side, and so on; the marking goes on until
// no cell has exactly one playable edge. The result does not depend on the order
// (a cell that has lost an edge never gets it back), and a cell with a single
// playable edge never survives. The one exception is a board that has only one
// playable edge left in total: that edge is kept, otherwise there would be no
// game at all.
void collapseDegenerateEdges(Board& board) {
    const double minimum = minimumPlayableEdgeLength(board.options);
    const std::size_t edgeCount = board.edges.size();
    std::vector<double> lengths(edgeCount, 0.0);
    std::vector<int> order;
    order.reserve(edgeCount);
    for (const Edge& edge : board.edges) {
        const double length = distance(edge.a, edge.b);
        lengths[static_cast<std::size_t>(edge.id)] = length;
        if (length < minimum) {
            order.push_back(edge.id);
        }
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const double la = lengths[static_cast<std::size_t>(a)];
        const double lb = lengths[static_cast<std::size_t>(b)];
        return la != lb ? la < lb : a < b;
    });

    std::vector<int> playableCount(board.cells.size(), 0);
    for (const Cell& cell : board.cells) {
        playableCount[static_cast<std::size_t>(cell.id)] =
            static_cast<int>(cell.edgeIds.size());
    }

    std::vector<char> collapsed(edgeCount, 0);
    std::size_t playable = edgeCount;
    auto collapse = [&](int edgeId) {
        const Edge& edge = board.edges[static_cast<std::size_t>(edgeId)];
        collapsed[static_cast<std::size_t>(edgeId)] = 1;
        board.collapsedSegments.push_back(Segment{edge.a, edge.b});
        --playableCount[static_cast<std::size_t>(edge.cellA)];
        --playableCount[static_cast<std::size_t>(edge.cellB)];
        --playable;
    };

    // Rule 1, shortest first.
    for (int edgeId : order) {
        if (playable <= 1) {
            break;
        }
        collapse(edgeId);
    }

    // Rule 2, repeated for every cell that is left with a single edge.
    std::vector<int> pending;
    for (const Cell& cell : board.cells) {
        if (playableCount[static_cast<std::size_t>(cell.id)] == 1) {
            pending.push_back(cell.id);
        }
    }
    for (std::size_t next = 0; next < pending.size() && playable > 1; ++next) {
        const Cell& cell = board.cells[static_cast<std::size_t>(pending[next])];
        if (playableCount[static_cast<std::size_t>(cell.id)] != 1) {
            continue;
        }
        for (int edgeId : cell.edgeIds) {
            if (collapsed[static_cast<std::size_t>(edgeId)] != 0) {
                continue;
            }
            const Edge& edge = board.edges[static_cast<std::size_t>(edgeId)];
            const int other = edge.cellA == cell.id ? edge.cellB : edge.cellA;
            collapse(edgeId);
            if (playableCount[static_cast<std::size_t>(other)] == 1) {
                pending.push_back(other);
            }
            break;
        }
    }

    if (board.collapsedSegments.empty()) {
        return;
    }

    // Compact the edge array and remap ids referenced by cells.
    std::vector<int> remap(board.edges.size(), -1);
    std::vector<Edge> kept;
    kept.reserve(board.edges.size());
    for (const Edge& edge : board.edges) {
        if (collapsed[static_cast<std::size_t>(edge.id)] != 0) {
            continue;
        }
        Edge copy = edge;
        copy.id = static_cast<int>(kept.size());
        remap[static_cast<std::size_t>(edge.id)] = copy.id;
        kept.push_back(copy);
    }

    for (Cell& cell : board.cells) {
        for (int& edgeId : cell.polygonEdgeIds) {
            if (edgeId < 0) {
                continue;
            }
            if (collapsed[static_cast<std::size_t>(edgeId)] != 0) {
                edgeId = -1;
                ++cell.collapsedEdgeCount;
            } else {
                edgeId = remap[static_cast<std::size_t>(edgeId)];
            }
        }
        cell.edgeIds.clear();
        for (int edgeId : cell.polygonEdgeIds) {
            if (edgeId >= 0 && std::find(cell.edgeIds.begin(), cell.edgeIds.end(), edgeId) == cell.edgeIds.end()) {
                cell.edgeIds.push_back(edgeId);
            }
        }
    }
    board.edges = std::move(kept);
}

} // namespace

int Board::totalScore() const {
    int total = 0;
    for (const Cell& item : cells) {
        total += item.score;
    }
    return total;
}

std::string validateBoardOptions(const BoardOptions& options) {
    if (!std::isfinite(options.width) || !std::isfinite(options.height) ||
        options.width <= 0.0 || options.height <= 0.0) {
        return "width and height must be finite and positive";
    }
    if (!std::isfinite(options.minDistance) || options.minDistance <= 0.0) {
        return "radius must be finite and positive";
    }
    if (!std::isfinite(options.minEdgeFraction) || options.minEdgeFraction < 0.0 ||
        options.minEdgeFraction > 1.0) {
        return "minimum edge fraction must be between 0 and 1";
    }
    if (options.attempts <= 0) {
        return "candidates per point must be at least 1";
    }
    if (options.maxScore < 1) {
        return "max score must be at least 1";
    }
    const double cellSize = options.minDistance / std::sqrt(2.0);
    const double estimatedCells =
        std::ceil(options.width / cellSize) * std::ceil(options.height / cellSize);
    if (!std::isfinite(estimatedCells) || estimatedCells > 50000000.0) {
        return "board is too dense for this radius; increase the radius";
    }
    return {};
}

double minimumPlayableEdgeLength(const BoardOptions& options) {
    // By default 12% of the Poisson radius: at the smallest supported window
    // the board is scaled by roughly 0.55 px per world unit, so this keeps
    // every playable edge at least ~3 px long instead of a sub-pixel sliver.
    return options.minEdgeFraction * options.minDistance;
}

Board buildBoard(const BoardOptions& options, BoardStats* statsOut) {
    const std::string error = validateBoardOptions(options);
    if (!error.empty()) {
        throw std::invalid_argument("board: " + error);
    }

    Board board;
    board.bounds = Rect{0.0, 0.0, options.width, options.height};
    board.options = options;
    board.sites = poissonDiskSample(
        options.width, options.height, options.minDistance, options.attempts, options.seed);

    const Rect& rect = board.bounds;
    const double tol = coordinateTolerance(rect);
    const std::size_t pointCount = board.sites.size();
    std::vector<std::vector<int>> neighbors(pointCount);

    if (pointCount >= 3) {
        try {
            std::vector<CDT::V2d<double>> cdtVertices;
            cdtVertices.reserve(pointCount);
            for (const Vec2& site : board.sites) {
                cdtVertices.push_back(CDT::V2d<double>(site.x, site.y));
            }

            CDT::Triangulation<double> triangulation;
            triangulation.insertVertices(cdtVertices);
            triangulation.eraseSuperTriangle();

            board.triangles.reserve(triangulation.triangles.size());
            for (const CDT::Triangle& source : triangulation.triangles) {
                Triangle triangle;
                for (int k = 0; k < 3; ++k) {
                    triangle.vertices[static_cast<std::size_t>(k)] =
                        static_cast<int>(source.vertices[static_cast<std::size_t>(k)]);
                }
                const Vec2 a = board.sites[static_cast<std::size_t>(triangle.vertices[0])];
                const Vec2 b = board.sites[static_cast<std::size_t>(triangle.vertices[1])];
                const Vec2 c = board.sites[static_cast<std::size_t>(triangle.vertices[2])];
                triangle.circumcenter = triangleCircumcenter(a, b, c, &triangle.circumradius);
                triangle.kept = std::isfinite(triangle.circumcenter.x) &&
                                std::isfinite(triangle.circumcenter.y) &&
                                rect.contains(triangle.circumcenter, tol);
                board.triangles.push_back(triangle);

                for (int k = 0; k < 3; ++k) {
                    const int u = triangle.vertices[static_cast<std::size_t>(k)];
                    const int v = triangle.vertices[static_cast<std::size_t>((k + 1) % 3)];
                    addNeighbor(neighbors, u, v);
                    addNeighbor(neighbors, v, u);
                }
            }
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string("Delaunay triangulation failed: ") + error.what());
        }
    } else if (pointCount == 2) {
        addNeighbor(neighbors, 0, 1);
        addNeighbor(neighbors, 1, 0);
    }

    board.cells.reserve(pointCount);
    std::vector<std::vector<int>> cellEdgeTags;
    cellEdgeTags.reserve(pointCount);
    const TaggedPolygon rectangle = makeRectanglePolygon(rect);
    for (std::size_t i = 0; i < pointCount; ++i) {
        TaggedPolygon polygon = rectangle;
        for (int other : neighbors[i]) {
            polygon = clipByBisector(polygon,
                                     board.sites[i],
                                     board.sites[static_cast<std::size_t>(other)],
                                     other,
                                     tol * 1e-3);
        }
        cleanPolygon(polygon, rect, tol);
        if (polygon.size() < 3 || signedPolygonArea(polygon) <= tol * tol) {
            throw std::runtime_error("Voronoi cell is empty or degenerate");
        }

        Cell cell;
        cell.id = static_cast<int>(i);
        cell.siteIndex = static_cast<int>(i);
        cell.site = board.sites[i];
        cell.polygon.reserve(polygon.size());
        std::vector<int> tags;
        tags.reserve(polygon.size());
        for (const TaggedVertex& vertex : polygon) {
            cell.polygon.push_back(vertex.point);
            tags.push_back(vertex.edgeTag);
        }
        board.cells.push_back(std::move(cell));
        cellEdgeTags.push_back(std::move(tags));
    }

    finishCellEdges(board, cellEdgeTags);
    collapseDegenerateEdges(board);

    std::mt19937_64 scoreRandom(options.seed ^ 0xd1b54a32d192ed03ULL);
    std::uniform_int_distribution<int> scoreDistribution(1, options.maxScore);
    for (Cell& cell : board.cells) {
        const int score = scoreDistribution(scoreRandom); // drawn for every cell, used or not
        // A cell without a playable edge is closed from the start and nobody
        // can claim it.
        cell.score = cell.edgeIds.empty() ? 0 : score;
    }

    board.stats = {};
    board.stats.points = board.sites.size();
    board.stats.triangles = board.triangles.size();
    for (const Triangle& triangle : board.triangles) {
        if (triangle.kept) {
            ++board.stats.keptTriangles;
        } else {
            ++board.stats.removedTriangles;
        }
    }
    board.stats.cells = board.cells.size();
    board.stats.edges = board.edges.size();
    for (const Cell& cell : board.cells) {
        board.stats.collapsedEdges += static_cast<std::size_t>(cell.collapsedEdgeCount);
    }
    board.stats.collapsedEdges /= 2; // every collapsed edge is counted twice
    for (const Cell& cell : board.cells) {
        board.stats.totalCellArea += polygonArea(cell.polygon);
    }
    if (statsOut) {
        *statsOut = board.stats;
    }
    return board;
}

} // namespace cells
