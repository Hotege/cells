#include "cells/mc/policy.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace cells::mc {
namespace {

constexpr int kMaxRollouts = 1000000;

// Keeps the best-ranked candidate seen so far, choosing uniformly among equals
// (reservoir sampling, so no candidate list has to be allocated).
struct BestCandidate {
    int edge = -1;
    double rank = -std::numeric_limits<double>::infinity();
    std::uint32_t ties = 0;

    void offer(int candidate, double candidateRank, Rng& rng) {
        if (candidateRank > rank) {
            edge = candidate;
            rank = candidateRank;
            ties = 1;
        } else if (candidateRank == rank && rng.below(++ties) == 0) {
            edge = candidate;
        }
    }
};

int parseRollouts(const std::string& text, const std::string& spec) {
    long long value = 0;
    if (text.empty() || text.size() > 7) {
        value = -1;
    } else {
        for (char c : text) {
            if (c < '0' || c > '9') {
                value = -1;
                break;
            }
            value = value * 10 + (c - '0');
        }
    }
    if (value < 1 || value > kMaxRollouts) {
        throw std::invalid_argument("policy: rollout count must be in [1, 1000000]: " + spec);
    }
    return static_cast<int>(value);
}

} // namespace

int RandomPolicy::choose(const PlayoutState& state, Rng& rng) const {
    return state.openEdge(
        static_cast<int>(rng.below(static_cast<std::uint32_t>(state.openEdgeCount()))));
}

int GreedyPolicy::choose(const PlayoutState& state, Rng& rng) const {
    const Topology& topology = state.topology();
    BestCandidate capture;
    BestCandidate safe;
    BestCandidate sacrifice;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        const Topology::Incidence& edge = topology.incidence(edgeId);
        int gain = 0;
        int exposed = 0; // points the opponent could take right after this move
        for (int cellId : {edge.cellA, edge.cellB}) {
            const int left = state.openEdgesAround(cellId);
            if (left == 1) {
                gain += topology.cellScore(cellId);
            } else if (left == 2) {
                exposed += topology.cellScore(cellId);
            }
        }
        if (gain > 0) {
            capture.offer(edgeId, gain, rng);
        } else if (exposed == 0) {
            safe.offer(edgeId, 0.0, rng);
        } else {
            sacrifice.offer(edgeId, -exposed, rng);
        }
    }
    if (capture.edge >= 0) {
        return capture.edge;
    }
    return safe.edge >= 0 ? safe.edge : sacrifice.edge;
}

FlatMonteCarloPolicy::FlatMonteCarloPolicy(int rollouts, std::shared_ptr<const Policy> rolloutPolicy)
    : rollouts_(rollouts), rollout_(std::move(rolloutPolicy)) {
    if (rollouts_ < 1 || rollouts_ > kMaxRollouts) {
        throw std::invalid_argument("policy: rollout count must be in [1, 1000000]");
    }
    if (!rollout_) {
        throw std::invalid_argument("policy: a rollout policy is required");
    }
}

std::string FlatMonteCarloPolicy::name() const {
    return (rollout_->name() == "random" ? std::string("mc") : "mc-" + rollout_->name()) + ":" +
           std::to_string(rollouts_);
}

int FlatMonteCarloPolicy::choose(const PlayoutState& state, Rng& rng) const {
    if (state.openEdgeCount() == 1) {
        return state.openEdge(0);
    }
    const int mover = state.currentPlayer();
    // Every candidate replays the same rollout streams.
    const std::uint64_t base = rng();
    BestCandidate best;
    PlayoutState scratch = state;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        long long margin = 0;
        for (int r = 0; r < rollouts_; ++r) {
            scratch = state;
            scratch.play(edgeId);
            Rng stream(streamSeed(base, static_cast<std::uint64_t>(r)));
            playToEnd(scratch, *rollout_, *rollout_, stream);
            margin += scratch.score(mover) - scratch.score(3 - mover);
        }
        best.offer(edgeId, static_cast<double>(margin), rng);
    }
    return best.edge;
}

std::shared_ptr<const Policy> makePolicy(const std::string& spec) {
    if (spec == "random") {
        return std::make_shared<RandomPolicy>();
    }
    if (spec == "greedy") {
        return std::make_shared<GreedyPolicy>();
    }
    const std::string::size_type colon = spec.find(':');
    if (colon != std::string::npos) {
        const std::string kind = spec.substr(0, colon);
        if (kind == "mc" || kind == "mc-greedy") {
            const int rollouts = parseRollouts(spec.substr(colon + 1), spec);
            return std::make_shared<FlatMonteCarloPolicy>(
                rollouts, makePolicy(kind == "mc" ? "random" : "greedy"));
        }
    }
    throw std::invalid_argument(
        "policy: expected random, greedy, mc:<rollouts> or mc-greedy:<rollouts>, got " + spec);
}

void playToEnd(PlayoutState& state, const Policy& player1, const Policy& player2, Rng& rng) {
    while (!state.isOver()) {
        const Policy& mover = state.currentPlayer() == 1 ? player1 : player2;
        state.play(mover.choose(state, rng));
    }
}

} // namespace cells::mc
