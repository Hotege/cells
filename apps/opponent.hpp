// The computer opponent of an interactive front end: which seats the computer
// holds, thinking on a worker thread, playing the moves and remembering what
// happened in its latest turn. No window system code here; the owner is woken
// through a callback and otherwise calls in from its own (single) UI thread.
#pragma once

#include "computer_player.hpp"

#include "cells/core.hpp"
#include "cells/mc/random.hpp"
#include "cells/mc/search.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cells::app {

struct Decision {
    int edgeId = -1;
    mc::SearchResult search; // filled by the search level only
    std::string error;       // set when the worker failed
};

// Asks a ComputerPlayer for a move without blocking the caller. The worker
// thread only ever sees its own copy of the game.
class BackgroundMover {
public:
    // `ready` runs on the worker thread once a decision waits in take(). It must
    // only wake the owner without waiting for it (post a message, not send one)
    // and must not call back into this object.
    explicit BackgroundMover(std::function<void()> ready = {}) : ready_(std::move(ready)) {}
    ~BackgroundMover() { cancel(); }

    BackgroundMover(const BackgroundMover&) = delete;
    BackgroundMover& operator=(const BackgroundMover&) = delete;

    // Starts deciding for the player to move, replacing any decision in
    // progress. The decision is held back until `minDuration` has passed, so
    // that a series of quick moves can be followed on screen.
    void start(const Game& game,
               ComputerPlayer player,
               std::chrono::milliseconds minDuration = std::chrono::milliseconds{0}) {
        cancel();
        cancelled_ = false;
        const auto earliest = std::chrono::steady_clock::now() + minDuration;
        player.cancel = &cancelled_;
        worker_ = std::thread([this, position = game, player, earliest]() mutable {
            work(position, player, earliest);
        });
    }

    // Stops the worker and drops its decision. Returns once the thread is gone,
    // which takes milliseconds even in the middle of a search.
    void cancel() {
        if (!worker_.joinable()) {
            return;
        }
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            cancelled_ = true;
        }
        wake_.notify_all();
        worker_.join();
        decision_.reset();
    }

    // True from start() until the decision has been taken or cancelled.
    bool busy() const { return worker_.joinable(); }

    // The finished decision, once; empty while the worker is still at it.
    std::optional<Decision> take() {
        std::optional<Decision> result;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            result.swap(decision_);
        }
        if (result) {
            worker_.join();
        }
        return result;
    }

private:
    void work(const Game& game,
              ComputerPlayer& player,
              std::chrono::steady_clock::time_point earliest) {
        Decision decision;
        try {
            if (player.level == ComputerPlayer::Level::Search && !game.isOver()) {
                decision.search = player.analyse(game);
                decision.edgeId = decision.search.edgeId;
            } else {
                decision.edgeId = player.choose(game);
            }
        } catch (const std::exception& error) {
            decision.error = error.what();
        }
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (wake_.wait_until(lock, earliest, [this] { return cancelled_.load(); })) {
                return;
            }
            decision_ = std::move(decision);
        }
        if (ready_) {
            ready_();
        }
    }

    const std::function<void()> ready_;
    std::thread worker_;
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Decision> decision_; // guarded by mutex_
};

class Opponent {
public:
    struct Settings {
        bool seat1 = false; // the computer plays player 1
        bool seat2 = false; // the computer plays player 2
        ComputerPlayer::Level level = ComputerPlayer::Level::Search;
        double thinkSeconds = 1.0; // search only
        unsigned threads = 0;      // search only, 0 = all
        std::chrono::milliseconds minMoveTime{350};

        bool plays(int seat) const { return (seat == 1 && seat1) || (seat == 2 && seat2); }
    };

    // A move the computer has just made.
    struct Report {
        MoveResult move;
        ComputerPlayer::Level level = ComputerPlayer::Level::Search;
        mc::SearchResult search;
        // Totals of the computer's current turn, this move included.
        int turnEdges = 0;
        int turnCells = 0;
        int turnPoints = 0;
        std::string error; // when set, no move was made
    };

    explicit Opponent(std::uint64_t seed, std::function<void()> ready = {})
        : seeds_(seed), mover_(std::move(ready)) {}

    const Settings& settings() const { return settings_; }
    // Drops any decision in progress; call resume() afterwards.
    void configure(const Settings& settings) {
        stop();
        settings_ = settings;
    }

    // True while the game waits for the computer, so the user must not move.
    bool toMove(const Game& game) const {
        return !game.isOver() && settings_.plays(game.currentPlayer());
    }

    bool thinking() const { return mover_.busy(); }

    // Starts thinking if it is the computer's turn and it is not already.
    void resume(const Game& game) {
        if (!toMove(game) || mover_.busy()) {
            return;
        }
        ComputerPlayer player(seeds_());
        player.level = settings_.level;
        player.thinkSeconds = settings_.thinkSeconds;
        player.threads = settings_.threads;
        thinkingEdges_ = game.remainingEdges();
        thinkingSeat_ = game.currentPlayer();
        thinkingLevel_ = settings_.level;
        mover_.start(game, player, settings_.minMoveTime);
    }

    // Must be called before the game is replaced or changed by anyone else.
    void stop() { mover_.cancel(); }

    // Forgets the latest turn: after a move by the user or on a new board.
    void forgetTurn() {
        recent_.clear();
        turnSeat_ = 0;
        turnCells_ = 0;
        turnPoints_ = 0;
        turnContinues_ = false;
    }

    // Edges of the computer's latest turn, oldest first, for highlighting.
    const std::vector<int>& recentEdges() const { return recent_; }

    // Call after being woken. Plays a finished decision into `game`; empty when
    // there is none. Does not start the next move: call resume() for that,
    // unless the report carries an error.
    std::optional<Report> update(Game& game) {
        std::optional<Decision> decision = mover_.take();
        if (!decision) {
            return std::nullopt;
        }
        // A decision about some other position is worthless.
        if (!toMove(game) || game.currentPlayer() != thinkingSeat_ ||
            game.remainingEdges() != thinkingEdges_) {
            return std::nullopt;
        }
        Report report;
        report.level = thinkingLevel_;
        report.search = std::move(decision->search);
        if (!decision->error.empty()) {
            report.error = std::move(decision->error);
            return report;
        }
        report.move = game.play(decision->edgeId);
        if (report.move.status != MoveStatus::Ok) {
            report.error = "the chosen edge cannot be played";
            return report;
        }
        if (!turnContinues_ || turnSeat_ != report.move.player) {
            forgetTurn();
        }
        turnSeat_ = report.move.player;
        turnContinues_ = report.move.extraTurn;
        recent_.push_back(report.move.edgeId);
        turnCells_ += static_cast<int>(report.move.closedCells.size());
        turnPoints_ += report.move.pointsGained;
        report.turnEdges = static_cast<int>(recent_.size());
        report.turnCells = turnCells_;
        report.turnPoints = turnPoints_;
        return report;
    }

private:
    Settings settings_;
    mc::Rng seeds_;
    int thinkingSeat_ = 0;
    int thinkingEdges_ = 0;
    ComputerPlayer::Level thinkingLevel_ = ComputerPlayer::Level::Search;
    std::vector<int> recent_;
    int turnSeat_ = 0;
    int turnCells_ = 0;
    int turnPoints_ = 0;
    bool turnContinues_ = false;
    BackgroundMover mover_; // last: its thread must end before anything else goes
};

// A few short lines about a computer move, for a narrow status area.
inline std::string describeMove(const Opponent::Report& report, const Game& game) {
    if (!report.error.empty()) {
        return "The computer could not move: " + report.error;
    }
    const MoveResult& move = report.move;
    std::string text = "Computer P" + std::to_string(move.player) + ": edge " +
                       std::to_string(move.edgeId);
    if (!move.closedCells.empty()) {
        const std::size_t count = move.closedCells.size();
        text += ", " + std::to_string(count) + (count == 1 ? " cell" : " cells") + " (+" +
                std::to_string(move.pointsGained) + ")";
    }
    text += ".";
    if (report.turnEdges > 1) {
        text += "\nThis turn: " + std::to_string(report.turnEdges) + " edges, +" +
                std::to_string(report.turnPoints) + ".";
    }
    if (report.level == ComputerPlayer::Level::Search && report.search.moves.size() > 1) {
        if (report.search.rollouts == 0) {
            text += "\nNo time to search: greedy move.";
        } else {
            const unsigned long long rollouts = report.search.rollouts;
            const bool thousands = rollouts >= 10000;
            char line[96];
            std::snprintf(line, sizeof(line), "\n%.1f s, %llu%s rollouts, est. margin %+.0f.",
                          report.search.seconds, thousands ? rollouts / 1000 : rollouts,
                          thousands ? "k" : "",
                          report.search.moves.front().stats.margin.mean());
            text += line;
        }
    }
    if (move.gameOver) {
        if (game.winner() == 0) {
            text += "\nFinal result: draw.";
        } else {
            text += "\nFinal result: P" + std::to_string(game.winner()) + " wins " +
                    std::to_string(game.score(1)) + ":" + std::to_string(game.score(2)) + ".";
        }
    }
    return text;
}

} // namespace cells::app
