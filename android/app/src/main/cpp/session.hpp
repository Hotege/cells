// The Android app's native session: one game and its computer opponent, with the
// same rules of engagement as the window in apps/cells_win32.cpp. No JNI and no
// Android code here.
#pragma once

#include "opponent.hpp"

#include "cells/core.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace cells::android {

// Voronoi edges shorter than this fraction of the radius are collapsed into
// walls when the board is built (BoardOptions::minEdgeFraction). The desktop
// default of 0.12 leaves edges of 3 to 6 dp on a phone screen, too short for a
// finger; at 0.35 the shortest edge is about 8 dp on the large preset and 12 dp
// on the medium one when the whole board is shown, and about 15% of the edges
// (instead of 5%) become walls. A saved game made with another value is
// recognised by its fingerprint and not restored.
constexpr double kMinEdgeFraction = 0.35;

// Not thread safe: call everything from one thread. `ready` runs on the
// computer's worker thread and must only post a notification.
class Session {
public:
    Session(const BoardOptions& options, std::uint64_t opponentSeed, std::function<void()> ready)
        : game_(start(options)), opponent_(opponentSeed, std::move(ready)) {}

    const Game& game() const { return game_; }
    // Every edge connected so far, in order; enough to restore the game.
    const std::vector<int>& history() const { return history_; }

    bool computersTurn() const { return opponent_.toMove(game_); }
    bool thinking() const { return opponent_.thinking(); }
    // The edge connected last, by either player; -1 before the first move.
    int lastEdge() const { return history_.empty() ? -1 : history_.back(); }

    void configure(const app::Opponent::Settings& settings) { opponent_.configure(settings); }
    void resume() { opponent_.resume(game_); }
    void stop() { opponent_.stop(); }

    // A move by the user; empty while it is the computer's turn.
    std::optional<MoveResult> playByHand(int edgeId) {
        if (computersTurn()) {
            return std::nullopt;
        }
        const MoveResult result = game_.play(edgeId);
        if (result.status == MoveStatus::Ok) {
            opponent_.forgetTurn();
            history_.push_back(edgeId);
        }
        return result;
    }

    // Plays a recorded game, whoever made the moves. All or nothing: returns
    // false and changes nothing when a move cannot be played.
    bool replay(const std::vector<int>& edges) {
        Game next = game_;
        for (int edgeId : edges) {
            if (next.play(edgeId).status != MoveStatus::Ok) {
                return false;
            }
        }
        opponent_.stop();
        opponent_.forgetTurn();
        history_.insert(history_.end(), edges.begin(), edges.end());
        game_ = std::move(next);
        return true;
    }

    // Call after being woken: plays the computer's finished decision, if any.
    std::optional<app::Opponent::Report> update() {
        std::optional<app::Opponent::Report> report = opponent_.update(game_);
        if (report && report->error.empty()) {
            history_.push_back(report->move.edgeId);
        }
        return report;
    }

private:
    static Game start(const BoardOptions& options) {
        Board board = buildBoard(options);
        if (board.edges.empty()) {
            throw std::invalid_argument("board: no playable edges; use a smaller radius");
        }
        return Game(std::move(board));
    }

    Game game_;
    std::vector<int> history_;
    app::Opponent opponent_; // last: its thread must end before anything else goes
};

} // namespace cells::android
