#include "cells/mc/playout.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace cells::mc {

Topology::Topology(const Board& board) {
    const int cellCount = static_cast<int>(board.cells.size());
    const int edgeCount = static_cast<int>(board.edges.size());

    edges_.reserve(board.edges.size());
    for (int i = 0; i < edgeCount; ++i) {
        const Edge& edge = board.edges[static_cast<std::size_t>(i)];
        if (edge.id != i || edge.cellA < 0 || edge.cellB < 0 || edge.cellA >= cellCount ||
            edge.cellB >= cellCount || edge.cellA == edge.cellB) {
            throw std::invalid_argument("topology: edge " + std::to_string(i) + " is inconsistent");
        }
        edges_.push_back({edge.cellA, edge.cellB});
    }

    cellScores_.reserve(board.cells.size());
    cellDegrees_.reserve(board.cells.size());
    std::vector<int> incidences(board.edges.size(), 0);
    for (int i = 0; i < cellCount; ++i) {
        const Cell& cell = board.cells[static_cast<std::size_t>(i)];
        // The set of edges the cell waits for, matching cells::Game.
        std::vector<int> needed = cell.edgeIds;
        for (int edgeId : cell.polygonEdgeIds) {
            if (edgeId >= 0) {
                needed.push_back(edgeId);
            }
        }
        std::sort(needed.begin(), needed.end());
        needed.erase(std::unique(needed.begin(), needed.end()), needed.end());
        for (int edgeId : needed) {
            if (edgeId < 0 || edgeId >= edgeCount) {
                throw std::invalid_argument("topology: cell references an invalid edge");
            }
            const Incidence& edge = edges_[static_cast<std::size_t>(edgeId)];
            if (cell.id != i || (edge.cellA != i && edge.cellB != i)) {
                throw std::invalid_argument("topology: cell references an edge it does not touch");
            }
            ++incidences[static_cast<std::size_t>(edgeId)];
        }
        cellScores_.push_back(cell.score);
        cellDegrees_.push_back(static_cast<int>(needed.size()));
    }
    totalScore_ = board.totalScore();
    for (int count : incidences) {
        if (count != 2) {
            throw std::invalid_argument("topology: every edge must be listed by both incident cells");
        }
    }

    // Cell -> edge adjacency, built from the validated incidences.
    cellOffsets_.assign(board.cells.size() + 1, 0);
    for (std::size_t i = 0; i < board.cells.size(); ++i) {
        cellOffsets_[i + 1] = cellOffsets_[i] + cellDegrees_[i];
    }
    cellEdgeIds_.resize(static_cast<std::size_t>(cellOffsets_.back()));
    std::vector<int> filled(cellOffsets_.begin(), cellOffsets_.end() - 1);
    for (int i = 0; i < edgeCount; ++i) {
        const Incidence& edge = edges_[static_cast<std::size_t>(i)];
        for (int cellId : {edge.cellA, edge.cellB}) {
            cellEdgeIds_[static_cast<std::size_t>(filled[static_cast<std::size_t>(cellId)]++)] = i;
        }
    }
}

PlayoutState::PlayoutState(const Topology& topology) : topology_(&topology) {
    const std::size_t cellCount = static_cast<std::size_t>(topology.cellCount());
    remaining_.resize(cellCount);
    for (std::size_t i = 0; i < cellCount; ++i) {
        remaining_[i] = topology.cellDegree(static_cast<int>(i));
    }
    owner_.assign(cellCount, 0);
    open_.reset(topology.edgeCount());
    for (int edgeId = 0; edgeId < topology.edgeCount(); ++edgeId) {
        open_.insert(edgeId);
    }
    rebuildEdgeSets();
}

void PlayoutState::rebuildEdgeSets() {
    capture_.reset(topology_->edgeCount());
    safe_.reset(topology_->edgeCount());
    for (int edgeId = 0; edgeId < topology_->edgeCount(); ++edgeId) {
        if (!open_.contains(edgeId)) {
            continue;
        }
        const Topology::Incidence& edge = topology_->incidence(edgeId);
        const int a = openEdgesAround(edge.cellA);
        const int b = openEdgesAround(edge.cellB);
        if (a == 1 || b == 1) {
            capture_.insert(edgeId);
        } else if (a > 2 && b > 2) {
            safe_.insert(edgeId);
        }
    }
}

void PlayoutState::trackEdgeSets(bool enabled) {
    if (enabled == tracking_) {
        return;
    }
    tracking_ = enabled;
    if (!enabled) {
        capture_.discard();
        safe_.discard();
    } else if (!isOver()) {
        rebuildEdgeSets();
    }
}

PlayoutState::PlayoutState(const Topology& topology, const Game& game) : PlayoutState(topology) {
    const Board& board = game.board();
    if (static_cast<int>(board.cells.size()) != topology.cellCount() ||
        static_cast<int>(board.edges.size()) != topology.edgeCount()) {
        throw std::invalid_argument("playout: topology does not belong to this game");
    }
    for (int edgeId = 0; edgeId < topology.edgeCount(); ++edgeId) {
        if (game.edgeConnected(edgeId)) {
            connect(edgeId);
        }
    }
    for (int cellId = 0; cellId < topology.cellCount(); ++cellId) {
        owner_[static_cast<std::size_t>(cellId)] = static_cast<char>(game.cellOwner(cellId));
    }
    scores_[1] = game.score(1);
    scores_[2] = game.score(2);
    currentPlayer_ = game.currentPlayer();
}

int PlayoutState::score(int player) const {
    return player == 1 || player == 2 ? scores_[player] : 0;
}

bool PlayoutState::isOpen(int edgeId) const {
    return edgeId >= 0 && edgeId < topology_->edgeCount() && open_.contains(edgeId);
}

int PlayoutState::cellOwner(int cellId) const {
    if (cellId < 0 || static_cast<std::size_t>(cellId) >= owner_.size()) {
        return 0;
    }
    return owner_[static_cast<std::size_t>(cellId)];
}

void PlayoutState::connect(int edgeId) {
    open_.erase(edgeId);
    const Topology::Incidence& edge = topology_->incidence(edgeId);
    if (!tracking_) {
        --remaining_[static_cast<std::size_t>(edge.cellA)];
        --remaining_[static_cast<std::size_t>(edge.cellB)];
        return;
    }
    capture_.erase(edgeId);
    safe_.erase(edgeId);
    for (int cellId : {edge.cellA, edge.cellB}) {
        const int left = --remaining_[static_cast<std::size_t>(cellId)];
        // A cell passes each of these thresholds once per game, so keeping the
        // sets current costs O(edges) over a whole playout.
        if (left == 2) {
            for (int other : topology_->cellEdges(cellId)) {
                safe_.erase(other);
            }
        } else if (left == 1) {
            for (int other : topology_->cellEdges(cellId)) {
                if (open_.contains(other)) {
                    safe_.erase(other);
                    capture_.insert(other);
                }
            }
        }
    }
}

int PlayoutState::play(int edgeId) {
    if (!isOpen(edgeId)) {
        throw std::invalid_argument("playout: edge " + std::to_string(edgeId) + " is not open");
    }
    connect(edgeId);

    const Topology::Incidence& edge = topology_->incidence(edgeId);
    int gained = 0;
    bool closed = false;
    for (int cellId : {edge.cellA, edge.cellB}) {
        if (cellClosed(cellId)) {
            owner_[static_cast<std::size_t>(cellId)] = static_cast<char>(currentPlayer_);
            gained += topology_->cellScore(cellId);
            closed = true;
        }
    }
    scores_[currentPlayer_] += gained;
    if (!closed) {
        currentPlayer_ = 3 - currentPlayer_;
    }
    return gained;
}

} // namespace cells::mc
