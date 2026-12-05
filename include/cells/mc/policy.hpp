// Monte Carlo layer: move selection strategies.
#pragma once

#include "cells/mc/playout.hpp"
#include "cells/mc/random.hpp"

#include <functional>
#include <memory>
#include <string>

namespace cells::mc {

// A strategy picks one open edge. Implementations must be immutable: one
// instance is shared by all worker threads, and all randomness comes from the
// generator passed in.
class Policy {
public:
    virtual ~Policy() = default;
    virtual std::string name() const = 0;
    // Precondition: !state.isOver().
    virtual int choose(const PlayoutState& state, Rng& rng) const = 0;
    // Override to return false when choose() never reads the capture or safe
    // edge sets of the state; playouts then run considerably faster.
    virtual bool usesEdgeSets() const { return true; }
};

// Uniform over all open edges. The baseline, and the cheapest rollout.
class RandomPolicy final : public Policy {
public:
    std::string name() const override { return "random"; }
    int choose(const PlayoutState& state, Rng& rng) const override;
    bool usesEdgeSets() const override { return false; }
};

// One-ply heuristic known from dots-and-boxes:
//   1. close cells when possible, preferring the most points;
//   2. otherwise play a safe edge, one that leaves no cell a single edge short;
//   3. otherwise give away as few immediate points as possible.
// Ties are broken uniformly at random.
class GreedyPolicy final : public Policy {
public:
    std::string name() const override { return "greedy"; }
    int choose(const PlayoutState& state, Rng& rng) const override;
};

// Flat Monte Carlo search: for every open edge, finish the game `rollouts`
// times with the rollout policy on both sides and keep the edge with the best
// mean final score margin for the mover. One decision costs about
// openEdges * rollouts playouts.
class FlatMonteCarloPolicy final : public Policy {
public:
    FlatMonteCarloPolicy(int rollouts, std::shared_ptr<const Policy> rolloutPolicy);

    std::string name() const override;
    int choose(const PlayoutState& state, Rng& rng) const override;
    bool usesEdgeSets() const override { return rollout_->usesEdgeSets(); }

private:
    int rollouts_;
    std::shared_ptr<const Policy> rollout_;
};

// Parses "random", "greedy", "mc:<rollouts>" (random rollouts per edge),
// "mc-greedy:<rollouts>" or "search:<rollouts>" (SearchPolicy, rollouts per
// decision). Throws std::invalid_argument otherwise.
std::shared_ptr<const Policy> makePolicy(const std::string& spec);

// Plays `state` to the end. `player1` and `player2` move for the respective
// seat.
void playToEnd(PlayoutState& state, const Policy& player1, const Policy& player2, Rng& rng);

// Asks long running work to give up. An empty function never does.
using AbortCheck = std::function<bool()>;

// The same, but polls `abort` every few moves and stops as soon as it returns
// true. Returns false when the game was left unfinished.
bool playToEnd(PlayoutState& state,
               const Policy& player1,
               const Policy& player2,
               Rng& rng,
               const AbortCheck& abort);

} // namespace cells::mc
