#include "cells/core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int gFailures = 0;
int gChecks = 0;

void check(bool condition, const std::string& message) {
    ++gChecks;
    if (!condition) {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void checkNear(double actual, double expected, double tolerance, const std::string& message) {
    check(std::abs(actual - expected) <= tolerance,
          message + " (actual=" + std::to_string(actual) + ", expected=" + std::to_string(expected) +
              ", tolerance=" + std::to_string(tolerance) + ")");
}

bool containsId(const std::vector<int>& ids, int value) {
    return std::find(ids.begin(), ids.end(), value) != ids.end();
}

void testPoisson() {
    for (std::uint64_t seed : {1ULL, 2ULL, 77ULL, 123456789ULL}) {
        const double w = 900.0;
        const double h = 560.0;
        const double r = 42.0;
        const auto points = cells::poissonDiskSample(w, h, r, 30, seed);
        check(!points.empty(), "Poisson sample is not empty");
        for (std::size_t i = 0; i < points.size(); ++i) {
            check(points[i].x >= 0.0 && points[i].x <= w && points[i].y >= 0.0 && points[i].y <= h,
                  "Poisson point lies in the rectangle");
            for (std::size_t j = i + 1; j < points.size(); ++j) {
                check(cells::distance(points[i], points[j]) >= r - 1e-9,
                      "Poisson pairwise distance respects the inhibition radius");
            }
        }
        const auto duplicate = cells::poissonDiskSample(w, h, r, 30, seed);
        check(points.size() == duplicate.size(), "Poisson sampling is deterministic for a fixed seed");
        bool same = true;
        for (std::size_t i = 0; i < points.size(); ++i) {
            same = same && cells::distanceSquared(points[i], duplicate[i]) < 1e-20;
        }
        check(same, "Poisson coordinates are reproducible for a fixed seed");
    }

    bool threw = false;
    try {
        (void)cells::poissonDiskSample(0.0, 10.0, 2.0, 10, 1);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "Poisson rejects invalid dimensions");
}

void testBoard(std::uint64_t seed,
               double width = 980.0,
               double height = 640.0,
               double radius = 54.0,
               int maxScore = 12) {
    cells::BoardOptions options;
    options.width = width;
    options.height = height;
    options.minDistance = radius;
    options.attempts = 30;
    options.maxScore = maxScore;
    options.seed = seed;

    cells::BoardStats stats;
    cells::Board board = cells::buildBoard(options, &stats);

    check(stats.points >= 1, "Board has at least one point");
    check(stats.triangles > 0, "Delaunay triangulation is not empty");
    check(stats.keptTriangles + stats.removedTriangles == stats.triangles,
          "Retained and removed triangle counts add up");
    check(stats.cells == board.sites.size(), "There is one Voronoi cell per site");
    check(stats.edges == board.edges.size(), "Reported edge count matches the board");
    std::size_t collapsed = 0;
    for (const cells::Cell& cell : board.cells) {
        collapsed += static_cast<std::size_t>(cell.collapsedEdgeCount);
    }
    check(stats.collapsedEdges == collapsed / 2, "Reported collapsed edge count matches the board");

    double totalArea = 0.0;
    for (const cells::Cell& cell : board.cells) {
        check(cell.id >= 0 && cell.id < static_cast<int>(board.cells.size()), "Cell id is valid");
        check(cell.polygon.size() >= 3, "Cell polygon has at least three vertices");
        const double area = cells::polygonArea(cell.polygon);
        check(area > 0.0, "Cell polygon is counter-clockwise with positive area");
        totalArea += area;
        // A cell without any playable edge is closed from the start and worth 0.
        check(cell.edgeIds.empty() ? cell.score == 0
                                   : cell.score >= 1 && cell.score <= options.maxScore,
              "Cell score is in [1, n], or 0 for a cell nobody can claim");
        check(cells::pointInPolygon(cell.site, cell.polygon), "The generating site lies inside its cell");
        check(cell.borderEdgeCount + cell.collapsedEdgeCount +
                      static_cast<int>(cell.edgeIds.size()) ==
                  static_cast<int>(cell.polygon.size()),
              "Every polygon edge is classified as wall, collapsed sliver, or playable");

        int countedWalls = 0;
        int countedCollapsed = 0;
        for (std::size_t i = 0; i < cell.polygon.size(); ++i) {
            const cells::Vec2& a = cell.polygon[i];
            const cells::Vec2& b = cell.polygon[(i + 1) % cell.polygon.size()];
            const cells::Vec2 midpoint = (a + b) * 0.5;
            const bool onVerticalWall = std::abs(midpoint.x - board.bounds.minX()) < 1e-4 ||
                                        std::abs(midpoint.x - board.bounds.maxX()) < 1e-4;
            const bool onHorizontalWall = std::abs(midpoint.y - board.bounds.minY()) < 1e-4 ||
                                          std::abs(midpoint.y - board.bounds.maxY()) < 1e-4;
            const bool wall = onVerticalWall || onHorizontalWall;
            const bool playable = cell.polygonEdgeIds.size() == cell.polygon.size() &&
                                  cell.polygonEdgeIds[i] >= 0;
            if (wall) {
                ++countedWalls;
            } else if (!playable) {
                ++countedCollapsed;
            }
        }
        check(countedWalls == cell.borderEdgeCount,
              "Wall count matches edges lying on the rectangle boundary");
        check(countedCollapsed == cell.collapsedEdgeCount,
              "Collapsed count matches non-wall polygon edges without a playable edge");

        for (int edgeId : cell.edgeIds) {
            check(edgeId >= 0 && edgeId < static_cast<int>(board.edges.size()), "Cell edge id is valid");
            check(containsId(cell.edgeIds, edgeId), "Cell edge id is listed once");
        }
    }
    checkNear(totalArea, options.width * options.height, options.width * options.height * 1e-7,
              "Clipped Voronoi cells tile the whole rectangle");

    std::vector<int> incidence(board.edges.size(), 0);
    for (const cells::Cell& cell : board.cells) {
        for (int edgeId : cell.edgeIds) {
            ++incidence[static_cast<std::size_t>(edgeId)];
        }
    }
    for (const cells::Edge& edge : board.edges) {
        check(edge.cellA >= 0 && edge.cellB >= 0 && edge.cellA != edge.cellB,
              "Edge references two cells");
        check(edge.cellA < static_cast<int>(board.cells.size()) &&
                  edge.cellB < static_cast<int>(board.cells.size()),
              "Edge cell references are in range");
        // Regression: sliver edges a fraction of a pixel long used to be
        // playable. A cell could look fully enclosed while such an invisible
        // edge was still open, so the cell was never scored.
        check(cells::distance(edge.a, edge.b) >=
                  cells::minimumPlayableEdgeLength(options) - 1e-9,
              "Every playable edge is long enough to be seen and clicked");
        check(containsId(board.cells[static_cast<std::size_t>(edge.cellA)].edgeIds, edge.id),
              "Edge is listed by cell A");
        check(containsId(board.cells[static_cast<std::size_t>(edge.cellB)].edgeIds, edge.id),
              "Edge is listed by cell B");
        check(incidence[static_cast<std::size_t>(edge.id)] == 2,
              "Each playable edge belongs to exactly two cells");
        check(board.bounds.contains((edge.a + edge.b) * 0.5, 0.0),
              "Every playable edge midpoint lies inside the rectangle (so it is clickable)");
    }

    for (const cells::Triangle& triangle : board.triangles) {
        const cells::Vec2& center = triangle.circumcenter;
        check(std::isfinite(center.x) && std::isfinite(center.y), "Circumcenter is finite");
        check(triangle.kept == board.bounds.contains(center, 1e-3),
              "Triangle is retained exactly when its circumcenter is inside the rectangle");
    }

    const cells::Board again = cells::buildBoard(options);
    check(again.sites.size() == board.sites.size(), "Board generation is deterministic (site count)");
    bool reproducible = again.cells.size() == board.cells.size();
    for (std::size_t i = 0; reproducible && i < board.cells.size(); ++i) {
        reproducible = again.cells[i].score == board.cells[i].score;
    }
    check(reproducible, "Board generation is deterministic (scores)");
}

void testGame(std::uint64_t seed) {
    cells::BoardOptions options;
    options.width = 760.0;
    options.height = 520.0;
    options.minDistance = 50.0;
    options.attempts = 30;
    options.maxScore = 9;
    options.seed = seed;

    cells::Game game(cells::buildBoard(options));
    const cells::Board& board = game.board();
    check(game.currentPlayer() == 1, "Player 1 starts");
    check(!game.isOver(), "A normal board starts with playable edges");
    check(game.remainingEdges() == static_cast<int>(board.edges.size()), "All edges start unconnected");

    std::mt19937_64 random(seed ^ 0xabcdefULL);
    int turnCount = 0;
    while (!game.isOver()) {
        const auto available = game.availableEdges();
        check(!available.empty(), "A running game has available edges");
        if (available.empty()) {
            break;
        }
        const int edgeId = available[static_cast<std::size_t>(random() % available.size())];
        const int beforePlayer = game.currentPlayer();
        const int beforeScore1 = game.score(1);
        const int beforeScore2 = game.score(2);
        const int beforeClosed = game.closedCellCount();
        check(!game.edgeConnected(edgeId), "Chosen edge is unconnected");

        const cells::MoveResult result = game.play(edgeId);
        check(result.status == cells::MoveStatus::Ok, "Valid move succeeds");
        check(result.player == beforePlayer, "Move is attributed to the current player");
        check(game.edgeConnected(edgeId), "Played edge becomes connected");
        check(game.edgeOwner(edgeId) == beforePlayer, "Played edge is owned by the player");
        check(!containsId(game.availableEdges(), edgeId), "Played edge leaves the available set");

        int expectedGain = 0;
        for (int cellId : result.closedCells) {
            expectedGain += board.cells[static_cast<std::size_t>(cellId)].score;
            check(game.cellClosed(cellId), "Reported closed cell is closed");
            check(game.cellOwner(cellId) == beforePlayer, "Closed cell is owned by the player");
        }
        check(result.pointsGained == expectedGain, "Gained points match closed cell scores");
        check(game.closedCellCount() == beforeClosed + static_cast<int>(result.closedCells.size()),
              "Closed cell count advances correctly");
        if (beforePlayer == 1) {
            check(game.score(1) - beforeScore1 == expectedGain, "Player 1 score increases correctly");
            check(game.score(2) == beforeScore2, "Player 2 score is unchanged");
        } else {
            check(game.score(2) - beforeScore2 == expectedGain, "Player 2 score increases correctly");
            check(game.score(1) == beforeScore1, "Player 1 score is unchanged");
        }

        if (result.extraTurn) {
            check(!result.closedCells.empty(), "An extra turn means at least one cell closed");
            check(game.currentPlayer() == beforePlayer, "Closing a cell keeps the turn");
        } else {
            check(game.currentPlayer() != beforePlayer, "A non-closing move passes the turn");
        }

        const cells::MoveResult replay = game.play(edgeId);
        check(replay.status == (result.gameOver ? cells::MoveStatus::GameOver
                                                : cells::MoveStatus::AlreadyConnected),
              "Replaying a connected edge is rejected");
        if (!result.gameOver) {
            check(game.currentPlayer() == (result.extraTurn ? beforePlayer : 3 - beforePlayer),
                  "Rejected replay does not change the turn");
        }

        ++turnCount;
        check(turnCount <= static_cast<int>(board.edges.size()), "Game terminates within the edge count");
    }

    check(game.isOver(), "Game ends after all edges are connected");
    check(game.remainingEdges() == 0, "No edges remain");
    check(game.availableEdges().empty(), "No moves remain");
    check(game.closedCellCount() == static_cast<int>(board.cells.size()), "All cells are closed at the end");
    int totalCellScore = 0;
    for (const cells::Cell& cell : board.cells) {
        totalCellScore += cell.score;
        check(game.cellClosed(cell.id), "Every cell is closed");
        if (cell.dead()) {
            check(game.cellOwner(cell.id) == 0, "A dead cell has no owner");
        } else {
            check(game.cellOwner(cell.id) == 1 || game.cellOwner(cell.id) == 2,
                  "Every other cell has an owner");
        }
    }
    check(game.score(1) + game.score(2) == totalCellScore, "All cell scores were awarded exactly once");
    check(game.board().totalScore() == totalCellScore, "Board::totalScore sums every cell score");
    check(game.winner() == 0 || game.winner() == 1 || game.winner() == 2, "Winner is valid");
    const cells::MoveResult afterGame = game.play(0);
    check(afterGame.status == cells::MoveStatus::GameOver, "Moves after game over are rejected");
}

// Deterministic reference model of the rules, derived from the cell boundary
// walk. Walls between two polygon edges always count as connected; the cell is
// closed when every polygon edge is either a wall or connected.
bool referenceCellClosed(const cells::Cell& cell, const std::vector<char>& connected) {
    for (std::size_t i = 0; i < cell.polygon.size(); ++i) {
        const int edgeId = cell.polygonEdgeIds[i];
        if (edgeId >= 0 && connected[static_cast<std::size_t>(edgeId)] == 0) {
            return false;
        }
    }
    return true;
}

void testCornerCellClosure() {
    // Regression: concave corner cells wrap two rectangle sides that meet in a
    // corner. A playable edge cutting one of those sides is already joined to
    // the rest of the boundary through the wall, so the cell can close and be
    // scored when its "last" edge is connected - it must never stay open.
    cells::BoardOptions options;
    options.width = 1000.0;
    options.height = 700.0;
    options.minDistance = 48.0;
    options.attempts = 30;
    options.maxScore = 9;
    int cornerCells = 0;
    int wrapperCells = 0;
    int playedCells = 0;
    for (std::uint64_t seed : {12345ULL, 1ULL, 7ULL, 31ULL, 5ULL}) {
        options.seed = seed;
        const cells::Board board = cells::buildBoard(options);
        std::mt19937 orderRandom(static_cast<std::uint32_t>(seed));
        for (const cells::Cell& cell : board.cells) {
            bool touchesCorner = false;
            for (const cells::Vec2& v : cell.polygon) {
                if ((v.x == 0.0 || v.x == options.width) &&
                    (v.y == 0.0 || v.y == options.height)) {
                    touchesCorner = true;
                }
            }
            if (touchesCorner) {
                ++cornerCells;
            }
            if (cell.edgeIds.size() < 2) {
                continue;
            }

            // Process the cell's own edges in a random order (re-seeded with the
            // cell id so that the ordering is genuinely varied) against a
            // reference model that only knows the board topology.
            std::vector<int> order = cell.edgeIds;
            std::mt19937 cellRandom(static_cast<std::uint32_t>(seed * 131ULL + static_cast<unsigned long long>(cell.id)));
            std::shuffle(order.begin(), order.end(), cellRandom);
            cells::Game game(board);
            bool referenceClosed = false;
            for (std::size_t k = 0; k < order.size(); ++k) {
                if (game.cellClosed(cell.id) != referenceClosed) {
                    check(false, "Game closure state matches the board boundary walk");
                    break;
                }
                const cells::MoveResult result = game.play(order[k]);
                std::vector<char> connected(board.edges.size(), 0);
                for (std::size_t j = 0; j <= k; ++j) {
                    connected[static_cast<std::size_t>(order[j])] = 1;
                }
                referenceClosed = referenceCellClosed(cell, connected);
                if (containsId(result.closedCells, cell.id) != referenceClosed) {
                    check(false, "Cell is scored exactly when its boundary walk is complete");
                    break;
                }
            }
            ++playedCells;
            if (touchesCorner && referenceClosed &&
                std::count_if(cell.polygonEdgeIds.begin(), cell.polygonEdgeIds.end(),
                              [](int id) { return id < 0; }) >= 2) {
                ++wrapperCells;
            }
        }
    }
    check(cornerCells > 0, "Corner cells exist on the regression boards");
    check(playedCells > 0, "Cells were exercised through the game API");
    check(wrapperCells > 0, "Corner cells bounded by two wall chains were exercised");
}

void testSliverEdgesCannotBlockScoring() {
    // Regression for the reported bug: near-collinear sites produce Voronoi
    // edges a fraction of a pixel long. A cell bounded by such a sliver looked
    // fully enclosed, but the rules still demanded the invisible edge, so the
    // cell was never scored and the corner stayed unclaimed.
    //
    // The floor below is the gameplay expectation, deliberately independent of
    // the board builder: a player must be able to see and aim at every edge.
    const double visibleFloorFraction = 0.05; // of the Poisson radius

    cells::BoardOptions options;
    options.width = 1000.0;
    options.height = 700.0;
    options.minDistance = 48.0;
    options.attempts = 30;
    options.maxScore = 9;
    int boardsWithCollapsed = 0;
    int checkedBoards = 0;
    for (std::uint64_t seed : {12345ULL, 1ULL, 7ULL, 31ULL, 2024ULL, 99ULL}) {
        options.seed = seed;
        const cells::Board board = cells::buildBoard(options);
        const double floorLength = visibleFloorFraction * options.minDistance;
        if (board.stats.collapsedEdges > 0) {
            ++boardsWithCollapsed;
        }
        ++checkedBoards;

        for (const cells::Edge& edge : board.edges) {
            check(cells::distance(edge.a, edge.b) >= floorLength,
                  "No playable edge is a sub-pixel sliver");
        }
        check(board.collapsedSegments.size() == board.stats.collapsedEdges,
              "Every collapsed sliver is reported as a drawn wall segment");
        // Collapsed slivers are no longer playable and belong to no player.
        for (const cells::Cell& cell : board.cells) {
            check(static_cast<int>(cell.edgeIds.size()) + cell.borderEdgeCount +
                      cell.collapsedEdgeCount ==
                  static_cast<int>(cell.polygon.size()),
                  "Collapsed slivers are excluded from the playable edges");
        }

        // Emulate a player who connects every edge they can actually see. Any
        // remaining open edge would be one they cannot aim at.
        cells::Game game(board);
        for (const cells::Edge& edge : board.edges) {
            if (cells::distance(edge.a, edge.b) >= floorLength) {
                (void)game.play(edge.id);
            }
        }
        int openVisibleCells = 0;
        for (const cells::Cell& cell : board.cells) {
            if (!game.cellClosed(cell.id)) {
                ++openVisibleCells;
            }
        }
        check(openVisibleCells == 0,
              "No cell stays unclaimed because of an edge the player cannot see");

        // Connecting the rest must end the game with every cell scored once.
        for (const cells::Edge& edge : board.edges) {
            (void)game.play(edge.id);
        }
        check(game.isOver(), "Connecting every edge ends the game");
        check(game.closedCellCount() == static_cast<int>(board.cells.size()),
              "Every cell is closed when the last edge is connected");
        int totalScore = 0;
        for (const cells::Cell& cell : board.cells) {
            totalScore += cell.score;
        }
        check(game.score(1) + game.score(2) == totalScore,
              "Every cell score is awarded exactly once");
    }
    check(checkedBoards > 0, "Regression boards were built");
    check(boardsWithCollapsed > 0,
          "The regression boards really contained degenerate sliver edges");
}

// True when two cells share a polygon edge (the same two end points).
bool sharePolygonEdge(const cells::Cell& a, const cells::Cell& b, double* lengthOut) {
    for (std::size_t i = 0; i < a.polygon.size(); ++i) {
        const cells::Vec2& p = a.polygon[i];
        const cells::Vec2& q = a.polygon[(i + 1) % a.polygon.size()];
        for (std::size_t j = 0; j < b.polygon.size(); ++j) {
            const cells::Vec2& r = b.polygon[j];
            const cells::Vec2& t = b.polygon[(j + 1) % b.polygon.size()];
            if ((cells::distance(p, r) < 1e-6 && cells::distance(q, t) < 1e-6) ||
                (cells::distance(p, t) < 1e-6 && cells::distance(q, r) < 1e-6)) {
                *lengthOut = cells::distance(p, q);
                return true;
            }
        }
    }
    return false;
}

void testNoCellClosesOnTheFirstMove() {
    // Regression for the reported bug: a corner cell with a single playable
    // edge was a free score for the first player. Such an edge is now marked as
    // connected from the start, like a sliver, which leaves a dead cell.
    struct Config { double width, height, radius, fraction; };
    int deadCells = 0;
    for (const Config& config : {Config{1000.0, 700.0, 48.0, 0.12},
                                 Config{700.0, 1000.0, 70.0, 0.12},
                                 Config{1000.0, 700.0, 100.0, 0.12},
                                 Config{300.0, 300.0, 100.0, 0.12},
                                 Config{700.0, 1000.0, 100.0, 0.35},
                                 Config{700.0, 1000.0, 70.0, 0.35},
                                 Config{700.0, 1000.0, 48.0, 0.35}}) {
        cells::BoardOptions options;
        options.width = config.width;
        options.height = config.height;
        options.minDistance = config.radius;
        options.minEdgeFraction = config.fraction;
        for (std::uint64_t seed = 1; seed <= 200; ++seed) {
            options.seed = seed;
            const cells::Board board = cells::buildBoard(options);
            const cells::Game start(board);
            for (const cells::Cell& cell : board.cells) {
                check(cell.edgeIds.size() != 1 || board.edges.size() == 1,
                      "No cell has a single playable edge");
                // Dead cells are closed from the start, belong to nobody and score 0;
                // every other cell is open.
                check(start.cellClosed(cell.id) == cell.dead(), "Only a dead cell starts closed");
                check(start.cellOwner(cell.id) == 0, "Nobody owns a cell before the first move");
                check(cell.dead() == cell.edgeIds.empty(), "A dead cell has no playable edge");
                check((cell.score == 0) == cell.dead(), "Dead cells, and only they, score 0");
                deadCells += cell.dead() ? 1 : 0;
            }
            for (const cells::Edge& edge : board.edges) {
                check(cells::distance(edge.a, edge.b) >=
                          cells::minimumPlayableEdgeLength(options) - 1e-9,
                      "Every playable edge is still long enough");
            }
            if (seed <= 12) {
                // The property that matters: no first move closes a cell.
                for (const cells::Edge& edge : board.edges) {
                    cells::Game game(board);
                    check(game.play(edge.id).closedCells.empty(), "No first move closes a cell");
                }
            }
        }
    }
    check(deadCells > 0, "The regression boards really contained dead cells");
}

void testSingleEdgeCascadeAndSides() {
    // Marking the last edge of a cell can leave the cell on the other side with
    // a single edge, which is then marked as well. Seed 177198 is one such board:
    // a corner cell is closed, and the side cell next to it, which had only two
    // playable edges, follows. The shared edge is far longer than any sliver.
    cells::BoardOptions options;
    options.width = 700.0;
    options.height = 1000.0;
    options.minDistance = 100.0;
    options.minEdgeFraction = 0.35;
    options.seed = 177198;
    {
        const cells::Board board = cells::buildBoard(options);
        std::vector<const cells::Cell*> dead;
        for (const cells::Cell& cell : board.cells) {
            if (cell.dead()) {
                dead.push_back(&cell);
            }
        }
        check(dead.size() == 2, "The cascade closes both cells");
        if (dead.size() == 2) {
            double length = 0.0;
            check(sharePolygonEdge(*dead[0], *dead[1], &length),
                  "The two dead cells are neighbours");
            check(length > 2.0 * cells::minimumPlayableEdgeLength(options),
                  "They were joined by a long edge, not a sliver");
            check(dead[0]->borderEdgeCount + dead[1]->borderEdgeCount == 3,
                  "One is a corner cell, the other lies against one wall");
        }
    }

    // The same bug away from the corners: a site hugging a wall gives a thin cell
    // whose four short diagonal edges are all just under the collapse threshold,
    // so it keeps one playable edge. These seeds were found by searching several
    // hundred thousand boards; each contains such a side cell.
    struct Case { double radius; std::uint64_t seed; };
    for (const Case& c : {Case{100.0, 193229ULL}, Case{100.0, 277458ULL},
                          Case{70.0, 75245ULL}, Case{48.0, 25541ULL}}) {
        options.minDistance = c.radius;
        options.seed = c.seed;
        const cells::Board board = cells::buildBoard(options);
        bool deadSideCell = false;
        for (const cells::Cell& cell : board.cells) {
            check(cell.edgeIds.size() != 1, "No side cell has a single playable edge");
            deadSideCell = deadSideCell || (cell.dead() && cell.borderEdgeCount == 1);
        }
        check(deadSideCell, "The regression seed really contained a single-edge side cell");
    }
}

void testNarrowAndTinyBoards() {
    // Marking the last edge of a cell takes an edge away from the cell on the
    // other side, which can then be left with a single edge and is marked as
    // well. On a narrow strip every cell has two neighbours, so this runs through
    // whole chains of cells. Whatever is left must still be a playable game: some
    // edge remains, no cell can be closed by one move, and every point is
    // awarded once.
    struct Config { double width, height, radius; };
    int chains = 0;
    int longJoins = 0;
    for (const double fraction : {0.12, 0.35}) {
        for (const Config& config : {Config{60.0, 600.0, 50.0}, Config{90.0, 90.0, 40.0},
                                     Config{250.0, 180.0, 80.0}, Config{120.0, 400.0, 60.0}}) {
            cells::BoardOptions options;
            options.width = config.width;
            options.height = config.height;
            options.minDistance = config.radius;
            options.minEdgeFraction = fraction;
            for (std::uint64_t seed = 1; seed <= 80; ++seed) {
                options.seed = seed;
                const cells::Board board = cells::buildBoard(options);
                if (board.cells.size() >= 2) {
                    check(!board.edges.empty(), "A board with several cells keeps a playable edge");
                }
                std::vector<const cells::Cell*> dead;
                for (const cells::Cell& cell : board.cells) {
                    check(cell.edgeIds.size() != 1 || board.edges.size() == 1,
                          "No cell has a single playable edge unless it is the only edge left");
                    if (cell.dead()) {
                        dead.push_back(&cell);
                    }
                }
                chains += dead.size() >= 3 ? 1 : 0;
                // Two dead neighbours that were joined by a long edge, not a sliver, were
                // closed one after the other: the second only lost its edge to the first.
                for (std::size_t a = 0; a < dead.size(); ++a) {
                    for (std::size_t b = a + 1; b < dead.size(); ++b) {
                        double length = 0.0;
                        if (sharePolygonEdge(*dead[a], *dead[b], &length) &&
                            length > 2.0 * cells::minimumPlayableEdgeLength(options)) {
                            ++longJoins;
                        }
                    }
                }

                cells::Game game(board);
                for (const cells::Edge& edge : board.edges) {
                    (void)game.play(edge.id);
                }
                check(game.isOver(), "The game ends when the last edge is connected");
                int total = 0;
                for (const cells::Cell& cell : board.cells) {
                    total += cell.score;
                    check(game.cellClosed(cell.id), "Every cell is closed at the end");
                }
                check(game.score(1) + game.score(2) == total, "Every point is awarded once");
                check(board.totalScore() == total, "Dead cells add nothing to the total score");
            }
        }
    }
    check(chains > 0, "Chains of dead cells were exercised");
    check(longJoins > 0, "The marking continued from one dead cell to its neighbour");
}

void testMinEdgeFraction() {
    cells::BoardOptions options;
    options.width = 700.0;
    options.height = 1000.0;
    options.minDistance = 48.0;
    checkNear(cells::minimumPlayableEdgeLength(options), 0.12 * 48.0, 1e-12,
              "The default minimum edge length is 12% of the radius");

    // A larger fraction collapses more short edges, and every edge that stays
    // playable is at least that long.
    cells::BoardOptions coarse = options;
    coarse.minEdgeFraction = 0.35;
    checkNear(cells::minimumPlayableEdgeLength(coarse), 0.35 * 48.0, 1e-12,
              "The minimum edge length follows the option");
    for (std::uint64_t seed : {1ULL, 7ULL, 31ULL, 2024ULL}) {
        options.seed = seed;
        coarse.seed = seed;
        const cells::Board fine = cells::buildBoard(options);
        const cells::Board board = cells::buildBoard(coarse);
        check(board.stats.collapsedEdges > fine.stats.collapsedEdges,
              "A larger minimum edge fraction collapses more edges");
        check(board.edges.size() < fine.edges.size(),
              "A larger minimum edge fraction leaves fewer playable edges");
        check(board.cells.size() == fine.cells.size(), "The cells themselves do not change");
        for (const cells::Edge& edge : board.edges) {
            check(cells::distance(edge.a, edge.b) >=
                      cells::minimumPlayableEdgeLength(coarse) - 1e-9,
                  "Every playable edge is at least the requested length");
        }
        for (const cells::Cell& cell : board.cells) {
            check(cell.edgeIds.size() != 1 || board.edges.size() == 1,
                  "No cell is left with a single playable edge");
        }
    }
}

void testEnclosedCellsAlwaysScore() {
    // Ground truth: a cell is scored exactly when every playable polygon edge
    // is connected; walls and collapsed slivers never need a move. Verified by
    // walking the boundary polygon instead of trusting internal counters.
    cells::BoardOptions options;
    options.width = 900.0;
    options.height = 620.0;
    options.minDistance = 46.0;
    options.attempts = 30;
    options.maxScore = 9;
    int exercised = 0;
    for (std::uint64_t seed : {3ULL, 11ULL, 42ULL, 777ULL}) {
        options.seed = seed;
        const cells::Board board = cells::buildBoard(options);
        std::mt19937 orderRandom(static_cast<std::uint32_t>(seed));
        for (const cells::Cell& cell : board.cells) {
            std::vector<int> order = cell.edgeIds;
            std::shuffle(order.begin(), order.end(), orderRandom);
            cells::Game game(board);
            std::vector<unsigned char> connected(board.edges.size(), 0);
            for (std::size_t k = 0; k < order.size(); ++k) {
                const bool expected = cell.isEnclosed(connected);
                check(game.cellClosed(cell.id) == expected,
                      "Cell closed state matches its boundary walk");
                const cells::MoveResult result = game.play(order[k]);
                connected[static_cast<std::size_t>(order[k])] = 1;
                if (containsId(result.closedCells, cell.id)) {
                    check(cell.isEnclosed(connected),
                          "Scoring a cell means its boundary walk is complete");
                }
            }
            check(game.cellClosed(cell.id), "A cell closes after its last edge");
            ++exercised;
        }
    }
    check(exercised > 0, "Cells were exercised against the boundary-walk model");
}

void testValidateBoardOptions() {
    cells::BoardOptions options;
    check(cells::validateBoardOptions(options).empty(), "Default options are valid");

    auto rejected = [](cells::BoardOptions candidate) {
        return !cells::validateBoardOptions(candidate).empty();
    };
    cells::BoardOptions bad = options;
    bad.width = 0.0;
    check(rejected(bad), "Zero width is rejected");
    bad = options;
    bad.height = -5.0;
    check(rejected(bad), "Negative height is rejected");
    bad = options;
    bad.width = std::numeric_limits<double>::quiet_NaN();
    check(rejected(bad), "NaN width is rejected");
    bad = options;
    bad.minDistance = 0.0;
    check(rejected(bad), "Zero radius is rejected");
    bad = options;
    bad.minEdgeFraction = -0.1;
    check(rejected(bad), "A negative minimum edge fraction is rejected");
    bad = options;
    bad.minEdgeFraction = 1.5;
    check(rejected(bad), "A minimum edge fraction above 1 is rejected");
    bad = options;
    bad.minEdgeFraction = std::numeric_limits<double>::quiet_NaN();
    check(rejected(bad), "A NaN minimum edge fraction is rejected");
    bad = options;
    bad.attempts = 0;
    check(rejected(bad), "Zero candidates is rejected");
    bad = options;
    bad.maxScore = 0;
    check(rejected(bad), "Zero max score is rejected");
    bad = options;
    bad.width = 5000.0;
    bad.height = 5000.0;
    bad.minDistance = 0.5;
    check(rejected(bad), "Impossibly dense board is rejected");

    // buildBoard must report the same reason it validates with.
    bool threw = false;
    try {
        (void)cells::buildBoard(bad);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "buildBoard rejects the same options");

    // Every accepted parameter set must produce a usable board.
    for (double radius : {8.0, 24.0, 64.0, 160.0}) {
        cells::BoardOptions candidate = options;
        candidate.minDistance = radius;
        candidate.maxScore = 4;
        check(cells::validateBoardOptions(candidate).empty(), "A reasonable radius is accepted");
        cells::Board board = cells::buildBoard(candidate);
        check(!board.cells.empty(), "Accepted options build a board");
        check(board.options.maxScore == 4, "Board keeps the requested max score");
    }
}

void testInvalidMoves() {
    cells::BoardOptions options;
    options.width = 500.0;
    options.height = 400.0;
    options.minDistance = 65.0;
    options.seed = 42;
    cells::Game game(cells::buildBoard(options));

    const int edgesBefore = game.remainingEdges();
    const cells::MoveResult negative = game.play(-1);
    check(negative.status == cells::MoveStatus::InvalidEdge, "Negative edge id is rejected");
    const cells::MoveResult tooLarge = game.play(100000);
    check(tooLarge.status == cells::MoveStatus::InvalidEdge, "Out-of-range edge id is rejected");
    check(game.currentPlayer() == 1, "Invalid moves do not change the player");
    check(game.remainingEdges() == edgesBefore, "Invalid moves do not change the board");

    if (!game.board().edges.empty()) {
        const cells::MoveResult valid = game.play(0);
        check(valid.status == cells::MoveStatus::Ok, "First edge can be connected");
        const int playerAfter = game.currentPlayer();
        const cells::MoveResult again = game.play(0);
        check(again.status == cells::MoveStatus::AlreadyConnected,
              "A connected edge cannot be connected again");
        check(game.currentPlayer() == playerAfter, "Rejected move leaves the turn unchanged");
    }
}

void testDegenerateSinglePoint() {
    cells::BoardOptions options;
    options.width = 100.0;
    options.height = 80.0;
    options.minDistance = 1000.0;
    options.attempts = 10;
    options.maxScore = 5;
    options.seed = 5;
    cells::Board board = cells::buildBoard(options);
    check(board.sites.size() == 1, "A large radius can produce a single site");
    check(board.cells.size() == 1, "A single site has one cell");
    check(board.edges.empty(), "A single cell has no playable edge");
    checkNear(cells::polygonArea(board.cells[0].polygon), 8000.0, 1e-6,
              "A single cell covers the rectangle");
    cells::Game game(std::move(board));
    check(game.isOver(), "A board without playable edges is already over");
    check(game.closedCellCount() == 1, "The wall-only cell is considered closed");
}

void testGeometryHelpers() {
    const std::vector<cells::Vec2> square = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    checkNear(cells::polygonArea(square), 4.0, 1e-12, "Polygon area");
    checkNear(cells::distance({0, 0}, {3, 4}), 5.0, 1e-12, "Distance");
    checkNear(cells::squaredDistanceToSegment({1, 1}, {0, 0}, {2, 0}), 1.0, 1e-12,
              "Point-to-segment distance");
    check(cells::pointInPolygon({1, 1}, square), "Point in polygon");
    check(!cells::pointInPolygon({3, 1}, square), "Point outside polygon");
}

} // namespace

int main() {
    try {
        testGeometryHelpers();
        testPoisson();
        for (std::uint64_t seed : {1ULL, 9ULL, 314159ULL}) {
            testBoard(seed);
        }
        testBoard(15345637964617214672ULL, 1023.0, 2269.0, 64.0, 9);
        testBoard(9216103089784180341ULL, 2448.0, 107.0, 96.0, 9);
        testBoard(7450415430882926426ULL, 1933.0, 1205.0, 73.0, 9);
        testCornerCellClosure();
        testNoCellClosesOnTheFirstMove();
        testSingleEdgeCascadeAndSides();
        testNarrowAndTinyBoards();
        testSliverEdgesCannotBlockScoring();
        testMinEdgeFraction();
        testEnclosedCellsAlwaysScore();
        for (std::uint64_t seed : {1ULL, 7ULL, 2024ULL}) {
            testGame(seed);
        }
        testValidateBoardOptions();
        testInvalidMoves();
        testDegenerateSinglePoint();
    } catch (const std::exception& error) {
        ++gFailures;
        std::cerr << "UNCAUGHT EXCEPTION: " << error.what() << '\n';
    }

    std::cout << gChecks << " checks, " << gFailures << " failures\n";
    return gFailures == 0 ? 0 : 1;
}
