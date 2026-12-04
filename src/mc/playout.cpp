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
        totalScore_ += cell.score;
    }
    for (int count : incidences) {
        if (count != 2) {
            throw std::invalid_argument("topology: every edge must be listed by both incident cells");
        }
    }
}

PlayoutState::PlayoutState(const Topology& topology) : topology_(&topology) {
    const std::size_t cellCount = static_cast<std::size_t>(topology.cellCount());
    const std::size_t edgeCount = static_cast<std::size_t>(topology.edgeCount());
    remaining_.resize(cellCount);
    for (std::size_t i = 0; i < cellCount; ++i) {
        remaining_[i] = topology.cellDegree(static_cast<int>(i));
    }
    owner_.assign(cellCount, 0);
    open_.resize(edgeCount);
    position_.resize(edgeCount);
    for (std::size_t i = 0; i < edgeCount; ++i) {
        open_[i] = static_cast<int>(i);
        position_[i] = static_cast<int>(i);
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
            const Topology::Incidence& edge = topology.incidence(edgeId);
            --remaining_[static_cast<std::size_t>(edge.cellA)];
            --remaining_[static_cast<std::size_t>(edge.cellB)];
            removeOpenEdge(edgeId);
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
    return edgeId >= 0 && static_cast<std::size_t>(edgeId) < position_.size() &&
           position_[static_cast<std::size_t>(edgeId)] >= 0;
}

int PlayoutState::cellOwner(int cellId) const {
    if (cellId < 0 || static_cast<std::size_t>(cellId) >= owner_.size()) {
        return 0;
    }
    return owner_[static_cast<std::size_t>(cellId)];
}

void PlayoutState::removeOpenEdge(int edgeId) {
    const int index = position_[static_cast<std::size_t>(edgeId)];
    const int last = open_.back();
    open_[static_cast<std::size_t>(index)] = last;
    position_[static_cast<std::size_t>(last)] = index;
    open_.pop_back();
    position_[static_cast<std::size_t>(edgeId)] = -1;
}

int PlayoutState::play(int edgeId) {
    if (!isOpen(edgeId)) {
        throw std::invalid_argument("playout: edge " + std::to_string(edgeId) + " is not open");
    }
    removeOpenEdge(edgeId);

    const Topology::Incidence& edge = topology_->incidence(edgeId);
    int gained = 0;
    bool closed = false;
    for (int cellId : {edge.cellA, edge.cellB}) {
        if (--remaining_[static_cast<std::size_t>(cellId)] == 0) {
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
