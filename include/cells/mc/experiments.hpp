// Monte Carlo layer: ready-made experiments on the Cells game.
//
// Each experiment satisfies the engine contract described in engine.hpp.
#pragma once

#include "cells/core.hpp"
#include "cells/mc/engine.hpp"
#include "cells/mc/playout.hpp"
#include "cells/mc/policy.hpp"
#include "cells/mc/statistics.hpp"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace cells::mc {

// ---------------------------------------------------------------------------
// Match: play many games from one position between policies A and B.

struct MatchStats {
    Proportion seat1Wins; // by seat: player 1 / player 2 of the game
    Proportion seat2Wins;
    Proportion aWins; // by policy
    Proportion bWins;
    RunningStat seat1Margin; // final score(P1) - score(P2)
    RunningStat aMargin;     // final score(A) - score(B)

    void merge(const MatchStats& other);
    std::uint64_t games() const { return aWins.trials(); }
    std::uint64_t draws() const { return games() - aWins.successes() - bWins.successes(); }
};

class MatchExperiment {
public:
    using Accumulator = MatchStats;
    struct Workspace {
        PlayoutState state;
    };

    // A plays seat 1 and B seat 2. With `alternateSeats` they swap on every odd
    // trial, which removes the first-mover advantage from the A/B comparison.
    // The topology behind `start` must outlive the experiment.
    MatchExperiment(PlayoutState start,
                    std::shared_ptr<const Policy> a,
                    std::shared_ptr<const Policy> b,
                    bool alternateSeats = false);

    Accumulator makeAccumulator() const { return {}; }
    Workspace makeWorkspace() const { return {start_}; }
    void trial(std::uint64_t index, Rng& rng, Workspace& workspace, Accumulator& out) const;

private:
    PlayoutState start_;
    std::shared_ptr<const Policy> a_;
    std::shared_ptr<const Policy> b_;
    bool alternateSeats_;
};

// Ends a match run once the 95% Wilson interval of A's win probability is at
// most +-halfWidth wide and at least minGames games have been played.
StopRule<MatchStats> stopWhenWinRateKnown(double halfWidth, std::uint64_t minGames = 200);

// ---------------------------------------------------------------------------
// Move evaluation: estimate the value of every open edge in one position.

struct MoveStats {
    Proportion wins;    // the mover ends the game ahead
    RunningStat margin; // final score(mover) - score(opponent)
};

struct MoveEvaluationStats {
    std::vector<MoveStats> moves; // parallel to MoveEvaluationExperiment::candidates()

    void merge(const MoveEvaluationStats& other);
};

// One trial plays one rollout for every candidate edge.
class MoveEvaluationExperiment {
public:
    using Accumulator = MoveEvaluationStats;
    struct Workspace {
        PlayoutState state;
        std::vector<int> margins; // of the trial in progress
    };

    // Evaluates every open edge of `start` ...
    MoveEvaluationExperiment(PlayoutState start, std::shared_ptr<const Policy> rollout);
    // ... or only the given ones. They must be open; duplicates are ignored.
    MoveEvaluationExperiment(PlayoutState start,
                             std::shared_ptr<const Policy> rollout,
                             std::vector<int> candidates);

    const std::vector<int>& candidates() const { return candidates_; }

    // Optional, for interrupting a run: a trial that sees `abort` return true
    // gives up and adds nothing, so that all candidates always rest on the same
    // number of rollouts. Called from all worker threads. Set it before the run.
    void setAbortCheck(AbortCheck abort) { abort_ = std::move(abort); }

    Accumulator makeAccumulator() const;
    Workspace makeWorkspace() const { return {start_, {}}; }
    void trial(std::uint64_t index, Rng& rng, Workspace& workspace, Accumulator& out) const;

private:
    PlayoutState start_;
    std::shared_ptr<const Policy> rollout_;
    std::vector<int> candidates_;
    AbortCheck abort_;
};

struct MoveEstimate {
    int edgeId = -1;
    MoveStats stats;
};

struct MoveRanking {
    std::vector<MoveEstimate> moves; // best mean margin first
    RunReport report;
};

// Runs a MoveEvaluationExperiment and sorts the result. Empty when the game is
// over. Note that the top estimate of many noisy candidates is biased upwards.
MoveRanking rankMoves(const PlayoutState& position,
                      std::shared_ptr<const Policy> rollout,
                      const RunOptions& options);

// ---------------------------------------------------------------------------
// Board ensemble: sample random boards and play one game on each.

struct BoardEnsembleStats {
    RunningStat cells;
    RunningStat edges;
    RunningStat collapsedEdges;
    RunningStat removedTriangleShare; // circumcenter outside the rectangle
    RunningStat totalScore;
    MatchStats match;

    void merge(const BoardEnsembleStats& other);
};

class BoardEnsembleExperiment {
public:
    using Accumulator = BoardEnsembleStats;
    struct Workspace {};

    // `options.seed` is ignored: every trial draws its own board seed. Throws
    // std::invalid_argument for invalid options.
    BoardEnsembleExperiment(BoardOptions options,
                            std::shared_ptr<const Policy> a,
                            std::shared_ptr<const Policy> b,
                            bool alternateSeats = false);

    Accumulator makeAccumulator() const { return {}; }
    Workspace makeWorkspace() const { return {}; }
    void trial(std::uint64_t index, Rng& rng, Workspace& workspace, Accumulator& out) const;

private:
    BoardOptions options_;
    std::shared_ptr<const Policy> a_;
    std::shared_ptr<const Policy> b_;
    bool alternateSeats_;
};

} // namespace cells::mc
