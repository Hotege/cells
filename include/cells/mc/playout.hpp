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

    // The edge ids a cell waits for.
    struct EdgeList {
        const int* first = nullptr;
        const int* last = nullptr;
        const int* begin() const { return first; }
        const int* end() const { return last; }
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
    EdgeList cellEdges(int cellId) const {
        const std::size_t cell = static_cast<std::size_t>(cellId);
        return {cellEdgeIds_.data() + cellOffsets_[cell], cellEdgeIds_.data() + cellOffsets_[cell + 1]};
    }

private:
    std::vector<Incidence> edges_;
    std::vector<int> cellScores_;
    std::vector<int> cellDegrees_; // distinct playable edges per cell
    std::vector<int> cellOffsets_; // cell -> first entry in cellEdgeIds_
    std::vector<int> cellEdgeIds_;
    int totalScore_ = 0;
};

// Unordered set of edge ids with constant time insert, erase and indexed access
// (so that a random member can be drawn directly).
class EdgeSet {
public:
    void reset(int edgeCount) {
        items_.clear();
        items_.reserve(static_cast<std::size_t>(edgeCount));
        position_.assign(static_cast<std::size_t>(edgeCount), -1);
    }
    // Empties the set without giving up its storage; reset() before reuse. A
    // discarded set costs next to nothing to copy.
    void discard() {
        items_.clear();
        position_.clear();
    }
    int size() const { return static_cast<int>(items_.size()); }
    int operator[](int index) const { return items_[static_cast<std::size_t>(index)]; }
    bool contains(int edgeId) const { return position_[static_cast<std::size_t>(edgeId)] >= 0; }
    void insert(int edgeId) {
        if (!contains(edgeId)) {
            position_[static_cast<std::size_t>(edgeId)] = size();
            items_.push_back(edgeId);
        }
    }
    void erase(int edgeId) {
        const int index = position_[static_cast<std::size_t>(edgeId)];
        if (index >= 0) {
            const int last = items_.back();
            items_[static_cast<std::size_t>(index)] = last;
            position_[static_cast<std::size_t>(last)] = index;
            items_.pop_back();
            position_[static_cast<std::size_t>(edgeId)] = -1;
        }
    }

private:
    std::vector<int> items_;
    std::vector<int> position_; // per edge: index in items_, or -1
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
    bool isOver() const { return open_.size() == 0; }
    int score(int player) const; // player is 1 or 2, otherwise 0

    // Open edges are addressed by position in an unordered list.
    int openEdgeCount() const { return open_.size(); }
    int openEdge(int index) const { return open_[index]; }
    bool isOpen(int edgeId) const;

    // Two subsets of the open edges, kept up to date move by move so that
    // heuristics do not have to scan the whole board:
    // capture edges close at least one cell when played now ...
    int captureEdgeCount() const { return capture_.size(); }
    int captureEdge(int index) const { return capture_[index]; }
    // ... safe edges close nothing and leave no cell a single edge short.
    int safeEdgeCount() const { return safe_.size(); }
    int safeEdge(int index) const { return safe_[index]; }

    // Keeping and copying the two subsets costs a good part of a random playout,
    // so they can be switched off while nothing reads them (playToEnd and the
    // experiments do this for policies whose usesEdgeSets() is false). While
    // off, both are empty.
    bool tracksEdgeSets() const { return tracking_; }
    void trackEdgeSets(bool enabled);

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
    EdgeSet open_;
    EdgeSet capture_;
    EdgeSet safe_;
    int scores_[3] = {0, 0, 0};
    int currentPlayer_ = 1;
    bool tracking_ = true;

    void rebuildEdgeSets();
    // Takes an open edge off the board and updates the cell counters and edge
    // sets; scoring and turn order are left to the caller.
    void connect(int edgeId);
};

} // namespace cells::mc
