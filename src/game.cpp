#include "cells/core.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cells {

Game::Game(Board board) : board_(std::move(board)) {
    const std::size_t cellCount = board_.cells.size();
    const std::size_t edgeCount = board_.edges.size();
    edgeConnected_.assign(edgeCount, 0);
    edgeOwner_.assign(edgeCount, 0);
    cellClosed_.assign(cellCount, 0);
    cellOwner_.assign(cellCount, 0);
    remainingEdges_ = static_cast<int>(edgeCount);

    for (const Edge& edge : board_.edges) {
        if (edge.id < 0 || static_cast<std::size_t>(edge.id) >= edgeCount) {
            throw std::invalid_argument("game: edge id is out of range");
        }
        if (edge.cellA < 0 || edge.cellB < 0 ||
            static_cast<std::size_t>(edge.cellA) >= cellCount ||
            static_cast<std::size_t>(edge.cellB) >= cellCount || edge.cellA == edge.cellB) {
            throw std::invalid_argument("game: edge must reference two distinct cells");
        }
    }

    for (std::size_t i = 0; i < cellCount; ++i) {
        const Cell& cell = board_.cells[i];
        if (cell.id != static_cast<int>(i)) {
            throw std::invalid_argument("game: cell ids must be contiguous");
        }
        for (int edgeId : cell.edgeIds) {
            if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= edgeCount) {
                throw std::invalid_argument("game: cell references an invalid edge");
            }
            const Edge& edge = board_.edges[static_cast<std::size_t>(edgeId)];
            if (edge.cellA != cell.id && edge.cellB != cell.id) {
                throw std::invalid_argument("game: cell references an edge it does not touch");
            }
        }
    }

    for (const Edge& edge : board_.edges) {
        const Cell& cellA = board_.cells[static_cast<std::size_t>(edge.cellA)];
        const Cell& cellB = board_.cells[static_cast<std::size_t>(edge.cellB)];
        if (std::find(cellA.edgeIds.begin(), cellA.edgeIds.end(), edge.id) == cellA.edgeIds.end() ||
            std::find(cellB.edgeIds.begin(), cellB.edgeIds.end(), edge.id) == cellB.edgeIds.end()) {
            throw std::invalid_argument("game: every edge must be listed by both incident cells");
        }
    }

    // Cells with no playable edge are enclosed from the start by walls alone.
    // They cannot be claimed by anybody, but they must not linger as "open".
    for (const Cell& cell : board_.cells) {
        if (cellEnclosed(cell)) {
            cellClosed_[static_cast<std::size_t>(cell.id)] = 1;
            ++closedCellCount_;
        }
    }

    if (remainingEdges_ == 0) {
        over_ = true;
    }
}

bool Game::cellEnclosed(const Cell& cell) const {
    for (int edgeId : cell.polygonEdgeIds) {
        if (edgeId >= 0 && static_cast<std::size_t>(edgeId) < edgeConnected_.size() &&
            edgeConnected_[static_cast<std::size_t>(edgeId)] == 0) {
            return false;
        }
    }
    for (int edgeId : cell.edgeIds) {
        if (edgeId >= 0 && static_cast<std::size_t>(edgeId) < edgeConnected_.size() &&
            edgeConnected_[static_cast<std::size_t>(edgeId)] == 0) {
            return false;
        }
    }
    return true;
}

int Game::score(int player) const {
    if (player < 1 || player > 2) {
        return 0;
    }
    return scores_[player];
}

bool Game::edgeConnected(int edgeId) const {
    return edgeId >= 0 && static_cast<std::size_t>(edgeId) < edgeConnected_.size() &&
           edgeConnected_[static_cast<std::size_t>(edgeId)] != 0;
}

int Game::edgeOwner(int edgeId) const {
    if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= edgeOwner_.size()) {
        return 0;
    }
    return edgeOwner_[static_cast<std::size_t>(edgeId)];
}

bool Game::cellClosed(int cellId) const {
    return cellId >= 0 && static_cast<std::size_t>(cellId) < cellClosed_.size() &&
           cellClosed_[static_cast<std::size_t>(cellId)] != 0;
}

int Game::cellOwner(int cellId) const {
    if (cellId < 0 || static_cast<std::size_t>(cellId) >= cellOwner_.size()) {
        return 0;
    }
    return cellOwner_[static_cast<std::size_t>(cellId)];
}

int Game::winner() const {
    if (!over_) {
        return -1;
    }
    if (scores_[1] > scores_[2]) {
        return 1;
    }
    if (scores_[2] > scores_[1]) {
        return 2;
    }
    return 0;
}

void Game::closeCell(int cellId, int player, MoveResult& result) {
    const std::size_t index = static_cast<std::size_t>(cellId);
    if (cellClosed_[index]) {
        return;
    }
    cellClosed_[index] = 1;
    cellOwner_[index] = player;
    const int value = board_.cells[index].score;
    scores_[player] += value;
    ++closedCellCount_;
    result.closedCells.push_back(cellId);
    result.pointsGained += value;
}

MoveResult Game::play(int edgeId) {
    MoveResult result;
    result.edgeId = edgeId;
    result.player = currentPlayer_;

    if (over_) {
        result.status = MoveStatus::GameOver;
        result.gameOver = true;
        return result;
    }
    if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= board_.edges.size()) {
        result.status = MoveStatus::InvalidEdge;
        return result;
    }
    if (edgeConnected_[static_cast<std::size_t>(edgeId)] != 0) {
        result.status = MoveStatus::AlreadyConnected;
        return result;
    }

    const Edge& edge = board_.edges[static_cast<std::size_t>(edgeId)];
    edgeConnected_[static_cast<std::size_t>(edgeId)] = 1;
    edgeOwner_[static_cast<std::size_t>(edgeId)] = currentPlayer_;
    --remainingEdges_;

    // Closure is decided by walking the cell boundary: walls and collapsed
    // degenerate segments are always "connected", every other polygon edge must
    // have been connected. This is exactly what the player sees on screen, and
    // it cannot drift from the edge bookkeeping.
    const int incident[2] = {edge.cellA, edge.cellB};
    for (int cellId : incident) {
        const std::size_t index = static_cast<std::size_t>(cellId);
        if (cellClosed_[index] != 0) {
            continue;
        }
        if (cellEnclosed(board_.cells[index])) {
            closeCell(cellId, currentPlayer_, result);
        }
    }

    result.status = MoveStatus::Ok;
    result.extraTurn = !result.closedCells.empty();
    if (!result.extraTurn) {
        currentPlayer_ = currentPlayer_ == 1 ? 2 : 1;
    }

    // The game is over only once every edge has been connected: at that point
    // every cell is enclosed and therefore closed and scored.
    if (remainingEdges_ == 0) {
        over_ = true;
    }
    result.gameOver = over_;
    return result;
}

std::vector<int> Game::availableEdges() const {
    std::vector<int> result;
    if (over_) {
        return result;
    }
    result.reserve(static_cast<std::size_t>(remainingEdges_));
    for (std::size_t i = 0; i < edgeConnected_.size(); ++i) {
        if (edgeConnected_[i] == 0) {
            result.push_back(static_cast<int>(i));
        }
    }
    return result;
}

} // namespace cells
