// Monte Carlo layer: choosing a move under a time or rollout budget.
//
// This is the entry point for a computer opponent. Instead of spreading the
// effort evenly over all open edges (FlatMonteCarloPolicy), the search uses
// sequential halving: it works in rounds, every surviving edge gets the same
// number of rollouts in a round, and the worse half is dropped afterwards, so
// most of the budget goes to the promising moves.
#pragma once

#include "cells/core.hpp"
#include "cells/mc/experiments.hpp"
#include "cells/mc/playout.hpp"
#include "cells/mc/policy.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cells::mc {

struct SearchOptions {
    // At least one of the two budgets must be set; with both, whichever runs
    // out first ends a round.
    std::chrono::milliseconds timeLimit{0}; // wall clock, 0 = no limit
    std::uint64_t maxRollouts = 0;          // total over all edges, 0 = no limit
    unsigned threads = 0;                   // 0 = one per hardware thread
    std::uint64_t seed = 1;
    std::shared_ptr<const Policy> rollout;  // both sides; null = greedy
    // Optional: set to true from another thread to end the search early.
    const std::atomic<bool>* cancel = nullptr;
};

struct SearchResult {
    // The chosen edge, or -1 when the game is over or the search was cancelled
    // before it started.
    int edgeId = -1;
    // Every open edge, best first: edges that survived more rounds come before
    // edges dropped earlier, each group ordered by mean margin. Margins of the
    // latter rest on fewer rollouts.
    std::vector<MoveEstimate> moves;
    std::uint64_t rollouts = 0;
    int rounds = 0;
    double seconds = 0.0;
    bool cancelled = false;
};

// Searches the position for the player to move. The topology behind `position`
// must stay alive and unchanged until the call returns.
//
// With only maxRollouts set the result depends on nothing but the position,
// seed and budget (not on the thread count). A time limit makes it depend on
// the speed of the machine.
//
// Every round gives each surviving edge at least one rollout, so very small
// rollout budgets are overshot. A time limit is overshot by at most about half
// of it (100 ms for very short limits); cancellation takes effect within a few
// moves of the rollouts in progress. If either strikes before every edge has
// had one rollout, the result has rollouts == 0 and edgeId is the greedy
// rule's choice.
SearchResult searchMove(const PlayoutState& position, const SearchOptions& options);

// Convenience overload for a running game; the game is only read.
SearchResult searchMove(const Game& game, const SearchOptions& options);

// The search with a fixed rollout budget per decision, as a Policy, so that it
// can be measured against other strategies. Runs single threaded: matches are
// already parallel.
class SearchPolicy final : public Policy {
public:
    explicit SearchPolicy(std::uint64_t rolloutsPerMove,
                          std::shared_ptr<const Policy> rollout = nullptr);

    std::string name() const override;
    int choose(const PlayoutState& state, Rng& rng) const override;
    bool usesEdgeSets() const override { return rollout_->usesEdgeSets(); }

private:
    std::uint64_t rolloutsPerMove_;
    std::shared_ptr<const Policy> rollout_;
};

} // namespace cells::mc
