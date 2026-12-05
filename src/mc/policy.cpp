#include "cells/mc/policy.hpp"

#include "cells/mc/search.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace cells::mc {
namespace {

constexpr int kMaxRollouts = 1000000;
constexpr int kMaxSearchRollouts = 10000000;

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

int parseRollouts(const std::string& text, const std::string& spec, int maximum) {
    long long value = 0;
    if (text.empty() || text.size() > 8) {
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
    if (value < 1 || value > maximum) {
        throw std::invalid_argument("policy: rollout count must be in [1, " +
                                    std::to_string(maximum) + "]: " + spec);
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
    // Points of the incident cells that currently miss exactly `left` edges.
    auto pointsAt = [&](int edgeId, int left) {
        const Topology::Incidence& edge = topology.incidence(edgeId);
        int points = 0;
        for (int cellId : {edge.cellA, edge.cellB}) {
            if (state.openEdgesAround(cellId) == left) {
                points += topology.cellScore(cellId);
            }
        }
        return points;
    };

    if (state.captureEdgeCount() > 0) {
        BestCandidate capture;
        for (int i = 0; i < state.captureEdgeCount(); ++i) {
            const int edgeId = state.captureEdge(i);
            capture.offer(edgeId, pointsAt(edgeId, 1), rng);
        }
        return capture.edge;
    }
    if (state.safeEdgeCount() > 0) {
        return state.safeEdge(
            static_cast<int>(rng.below(static_cast<std::uint32_t>(state.safeEdgeCount()))));
    }
    // Every remaining edge hands something over; this needs a scan, but only
    // happens once the safe edges have run out.
    BestCandidate sacrifice;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        sacrifice.offer(edgeId, -pointsAt(edgeId, 2), rng);
    }
    return sacrifice.edge;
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
    PlayoutState origin = state;
    if (!rollout_->usesEdgeSets()) {
        origin.trackEdgeSets(false);
    }
    PlayoutState scratch = origin;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        long long margin = 0;
        for (int r = 0; r < rollouts_; ++r) {
            scratch = origin;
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
        if (kind == "search") {
            return std::make_shared<SearchPolicy>(static_cast<std::uint64_t>(
                parseRollouts(spec.substr(colon + 1), spec, kMaxSearchRollouts)));
        }
        if (kind == "mc" || kind == "mc-greedy") {
            const int rollouts = parseRollouts(spec.substr(colon + 1), spec, kMaxRollouts);
            return std::make_shared<FlatMonteCarloPolicy>(
                rollouts, makePolicy(kind == "mc" ? "random" : "greedy"));
        }
    }
    throw std::invalid_argument(
        "policy: expected random, greedy, mc:<rollouts>, mc-greedy:<rollouts> or "
        "search:<rollouts>, got " + spec);
}

namespace {

// Moves between two polls of an abort check. Small enough to react quickly on
// huge boards, where one greedy move can scan every edge.
constexpr int kMovesPerAbortCheck = 64;

template <class GiveUp>
void playMoves(PlayoutState& state,
               const Policy& player1,
               const Policy& player2,
               Rng& rng,
               GiveUp giveUp) {
    const bool tracked = state.tracksEdgeSets();
    state.trackEdgeSets(player1.usesEdgeSets() || player2.usesEdgeSets());
    while (!state.isOver() && !giveUp()) {
        const Policy& mover = state.currentPlayer() == 1 ? player1 : player2;
        state.play(mover.choose(state, rng));
    }
    state.trackEdgeSets(tracked);
}

} // namespace

void playToEnd(PlayoutState& state, const Policy& player1, const Policy& player2, Rng& rng) {
    playMoves(state, player1, player2, rng, [] { return false; });
}

bool playToEnd(PlayoutState& state,
               const Policy& player1,
               const Policy& player2,
               Rng& rng,
               const AbortCheck& abort) {
    int untilPoll = 0; // poll before the first move
    playMoves(state, player1, player2, rng, [&] {
        if (!abort || untilPoll-- > 0) {
            return false;
        }
        untilPoll = kMovesPerAbortCheck - 1;
        return abort();
    });
    return state.isOver();
}

} // namespace cells::mc
