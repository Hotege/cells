// Monte Carlo layer: a compact game state for fast playouts.
//
// cells::Game owns a whole Board (sites, triangles, polygons) and is made for
// one interactive match. Simulation needs millions of cheap resets, so the
// rules are mirrored here on a topology-only view: an immutable Topology shared
// by all threads plus a small, copyable PlayoutState. The test suite replays
// identical games through both implementations to keep them in lockstep.
#pragma once

#include "cells/core.hpp"

#include <cstdint>
#include <vector>

namespace cells::mc {

// Rule-relevant structure of a board: which two cells each edge separates, how
// many edges each cell needs and what it is worth. Immutable after
// construction, so it can be shared between threads without locking.
class Topology {
public:
    struct Incidence {
        int cellA = -1;
        int cellB = -1;
    };

    // Throws std::invalid_argument when the board is inconsistent (the same
    // checks cells::Game performs).
    explicit Topology(const Board& board);

    int edgeCount() const { return static_cast<int>(edges_.size()); }
    int cellCount() const { return static_cast<int>(cellScores_.size()); }
    const Incidence& incidence(int edgeId) const { return edges_[static_cast<std::size_t>(edgeId)]; }
    int cellScore(int cellId) const { return cellScores_[static_cast<std::size_t>(cellId)]; }
    int cellDegree(int cellId) const { return cellDegrees_[static_cast<std::size_t>(cellId)]; }
    int totalScore() const { return totalScore_; }

private:
    std::vector<Incidence> edges_;
    std::vector<int> cellScores_;
    std::vector<int> cellDegrees_; // distinct playable edges per cell
    int totalScore_ = 0;
};

// Mutable state of one simulated game. Copying it (or assigning onto an
// existing instance, which reuses the buffers) forks the game.
//
// The state refers to its Topology without owning it: the Topology must outlive
// every state built on it.
class PlayoutState {
public:
    // The opening position.
    explicit PlayoutState(const Topology& topology);
    // The current position of a running (or finished) game. `topology` must have
    // been built from game.board().
    PlayoutState(const Topology& topology, const Game& game);

    PlayoutState(const Topology&&) = delete;
    PlayoutState(const Topology&&, const Game&) = delete;

    const Topology& topology() const { return *topology_; }

    int currentPlayer() const { return currentPlayer_; }
    bool isOver() const { return open_.empty(); }
    int score(int player) const; // player is 1 or 2, otherwise 0

    // Open edges are addressed by position in an unordered list.
    int openEdgeCount() const { return static_cast<int>(open_.size()); }
    int openEdge(int index) const { return open_[static_cast<std::size_t>(index)]; }
    bool isOpen(int edgeId) const;

    // Edges a cell still needs before it closes.
    int openEdgesAround(int cellId) const { return remaining_[static_cast<std::size_t>(cellId)]; }
    bool cellClosed(int cellId) const { return openEdgesAround(cellId) == 0; }
    int cellOwner(int cellId) const; // 0 = unclaimed

    // Connects an open edge and returns the points gained. The player keeps the
    // turn when at least one cell closed. Throws std::invalid_argument when the
    // edge is not open.
    int play(int edgeId);

private:
    const Topology* topology_;
    std::vector<int> remaining_;  // per cell: open edges left
    std::vector<char> owner_;     // per cell
    std::vector<int> open_;       // open edge ids, unordered
    std::vector<int> position_;   // per edge: index in open_, or -1
    int scores_[3] = {0, 0, 0};
    int currentPlayer_ = 1;

    void removeOpenEdge(int edgeId);
};

} // namespace cells::mc
