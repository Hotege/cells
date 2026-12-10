// Cells: Poisson-disk Delaunay/Voronoi area-claiming game.
// Core library public API. UI code must only depend on this header.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cells {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    Vec2() = default;
    Vec2(double x_, double y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& other) const { return {x + other.x, y + other.y}; }
    Vec2 operator-(const Vec2& other) const { return {x - other.x, y - other.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    Vec2 operator/(double s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& other) { x += other.x; y += other.y; return *this; }
    Vec2& operator-=(const Vec2& other) { x -= other.x; y -= other.y; return *this; }
};

double dot(const Vec2& a, const Vec2& b);
double cross(const Vec2& a, const Vec2& b);
double lengthSquared(const Vec2& v);
double length(const Vec2& v);
double distanceSquared(const Vec2& a, const Vec2& b);
double distance(const Vec2& a, const Vec2& b);

struct Rect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    double minX() const { return x; }
    double minY() const { return y; }
    double maxX() const { return x + width; }
    double maxY() const { return y + height; }
    bool contains(const Vec2& p, double tolerance = 0.0) const;
    Vec2 center() const { return {x + width * 0.5, y + height * 0.5}; }
};

// Parameters accepted by the board generator.
struct BoardOptions {
    double width = 1000.0;       // w: rectangle width
    double height = 700.0;       // h: rectangle height
    double minDistance = 48.0;   // r: Poisson-disk inhibition radius
    int attempts = 30;           // k: candidates per active point
    int maxScore = 9;            // n: scores are uniform integers in [1, n]
    std::uint64_t seed = 0x9e3779b97f4a7c15ULL;
    // Voronoi edges shorter than minEdgeFraction * r are collapsed into walls,
    // and so is the last playable edge of any cell that would otherwise be closed
    // by a single move; see minimumPlayableEdgeLength(). A UI driven by a finger
    // needs a larger value than one driven by a mouse.
    double minEdgeFraction = 0.12;
};

// One triangle of the CDT Delaunay triangulation.
struct Triangle {
    std::array<int, 3> vertices{{0, 0, 0}}; // indices into Board::sites
    Vec2 circumcenter;
    double circumradius = 0.0;
    bool kept = false; // circumcenter lies inside the rectangle
};

// A bounded Voronoi cell. The polygon is ordered counter-clockwise.
// A polygon edge is non-playable when it lies on the rectangle border (a wall)
// or when the underlying Voronoi edge was collapsed into a wall; see
// minimumPlayableEdgeLength().
struct Cell {
    int id = -1;
    int siteIndex = -1;
    Vec2 site;
    std::vector<Vec2> polygon;
    std::vector<int> edgeIds; // playable Voronoi edges only, in polygon order
    // For every polygon edge i: id of the playable edge, or -1 when the edge is
    // a wall / a collapsed degenerate boundary.
    std::vector<int> polygonEdgeIds;
    int borderEdgeCount = 0;    // polygon edges lying on the rectangle border
    int collapsedEdgeCount = 0; // Voronoi edges collapsed to walls
    // Random value in [1, maxScore], or 0 for a dead cell (see dead()).
    int score = 0;

    // True when every polygon edge is either a wall, collapsed, or connected.
    // `connected` is indexed by edge id and is false for invalid ids.
    bool isEnclosed(const std::vector<unsigned char>& connected) const;

    // A dead cell has no playable edge: the walls and the edges marked as
    // connected when the board was built (see minimumPlayableEdgeLength()) already
    // enclose it. It is closed from the start, nobody can claim it, and its score
    // is 0. Every user interface asks this instead of working it out for itself,
    // and shows such a cell as dead (grey, no score).
    bool dead() const { return edgeIds.empty(); }
};

// A playable Voronoi edge shared by exactly two cells.
struct Edge {
    int id = -1;
    Vec2 a;
    Vec2 b;
    int cellA = -1;
    int cellB = -1;
};

struct BoardStats {
    std::size_t points = 0;
    std::size_t triangles = 0;
    std::size_t keptTriangles = 0;
    std::size_t removedTriangles = 0;
    std::size_t cells = 0;
    std::size_t edges = 0;            // playable edges
    std::size_t collapsedEdges = 0;   // edges collapsed into walls
    double totalCellArea = 0.0;
};

// A straight boundary piece of the board silhouette.
struct Segment {
    Vec2 a;
    Vec2 b;
};

// The immutable, generated game board.
struct Board {
    Rect bounds;
    BoardOptions options;
    std::vector<Vec2> sites;
    std::vector<Triangle> triangles; // all Delaunay triangles, with kept flags
    std::vector<Cell> cells;
    std::vector<Edge> edges;
    // Voronoi edges collapsed into walls (too short, or the last edge of a cell
    // that one move would close). They are no longer playable, but they are
    // still part of the cells' outline, so renderers should draw them as
    // connected edges instead of leaving a gap.
    std::vector<Segment> collapsedSegments;
    BoardStats stats;

    // Convenience accessors; they check bounds and return null when invalid.
    const Cell* cell(int id) const;
    const Edge* edge(int id) const;

    // Sum of all cell scores, i.e. every point that can be won on this board
    // (dead cells score 0). At the end of a game the two players' scores add up
    // to this. Every user interface asks this instead of adding the cells up.
    int totalScore() const;
};

// Returns an empty string when the options can be used, otherwise a short
// human-readable reason. buildBoard() throws std::invalid_argument with the
// same message, so a UI can validate input before rebuilding.
std::string validateBoardOptions(const BoardOptions& options);

// Every playable edge is at least this long. Shorter Voronoi edges are
// numerical slivers produced by near-collinear sites: on screen they are a
// fraction of a pixel, so a cell could look fully enclosed while one invisible
// edge was still open and the cell was never scored. Such edges are collapsed
// into walls while building the board.
//
// Collapsing can leave a cell with a single playable edge, usually in a corner,
// and one move would then close it for whoever plays first. That last edge is
// collapsed as well, which closes the cell from the start with a score of 0 and
// may in turn leave a neighbour with a single edge; this repeats until no cell
// is left with exactly one playable edge. The only exception is a board with a
// single playable edge in total, which keeps it so that there is a game.
double minimumPlayableEdgeLength(const BoardOptions& options);

// Generate a maximal-ish Poisson-disk point set in [0,w] x [0,h].
// Guarantees pairwise distances >= minDistance (up to floating-point noise).
std::vector<Vec2> poissonDiskSample(double width,
                                    double height,
                                    double minDistance,
                                    int attempts,
                                    std::uint64_t seed);

// Full pipeline: Poisson sampling -> CDT Delaunay -> circumcenter filtering ->
// bounded Voronoi diagram clipped to the rectangle -> random scores.
// Throws std::invalid_argument for invalid options and std::runtime_error if
// the geometry cannot be constructed.
Board buildBoard(const BoardOptions& options, BoardStats* statsOut = nullptr);

enum class MoveStatus {
    Ok,
    GameOver,
    InvalidEdge,
    AlreadyConnected
};

struct MoveResult {
    MoveStatus status = MoveStatus::InvalidEdge;
    int edgeId = -1;
    int player = 0;
    std::vector<int> closedCells;
    int pointsGained = 0;
    bool extraTurn = false;
    bool gameOver = false;
};

// Stateful two-player game on a generated board. All rules live here; the UI
// only visualizes state and forwards a chosen edge index.
class Game {
public:
    explicit Game(Board board);

    const Board& board() const { return board_; }

    int currentPlayer() const { return currentPlayer_; }
    bool isOver() const { return over_; }
    int remainingEdges() const { return remainingEdges_; }
    int closedCellCount() const { return closedCellCount_; }

    int score(int player) const;          // player is 1 or 2
    bool edgeConnected(int edgeId) const; // false for an invalid edge id
    int edgeOwner(int edgeId) const;      // 0 when unconnected/invalid
    bool cellClosed(int cellId) const;
    int cellOwner(int cellId) const;      // 0 = unclaimed

    // Returns 0 for a draw, 1/2 for a winner, or -1 while the game is running.
    int winner() const;

    // Connect one edge. If one or more cells close, the player scores them and
    // keeps the turn (a single extra turn even when several cells close).
    MoveResult play(int edgeId);

    // All currently playable edge ids. Empty after the game has ended.
    std::vector<int> availableEdges() const;

private:
    Board board_;
    int currentPlayer_ = 1;
    int scores_[3] = {0, 0, 0};
    std::vector<char> edgeConnected_;
    std::vector<int> edgeOwner_;
    std::vector<char> cellClosed_;
    std::vector<int> cellOwner_;
    int remainingEdges_ = 0;
    int closedCellCount_ = 0;
    bool over_ = false;

    bool cellEnclosed(const Cell& cell) const;
    void closeCell(int cellId, int player, MoveResult& result);
};

// Small geometry helpers used by UIs and tests.
double polygonArea(const std::vector<Vec2>& polygon);
Vec2 polygonCentroid(const std::vector<Vec2>& polygon);
bool pointInPolygon(const Vec2& point, const std::vector<Vec2>& polygon);
double squaredDistanceToSegment(const Vec2& point, const Vec2& a, const Vec2& b);

} // namespace cells
