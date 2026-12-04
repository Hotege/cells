#include "cells/mc/search.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cells::mc {
namespace {

using Clock = std::chrono::steady_clock;

// Upper bound on the replicates of a round that is limited by time only.
constexpr std::uint64_t kUnlimited = 1ULL << 40;
// Rollouts merged between two checks of the clock and the cancel flag, when the
// candidate set is smaller than this.
constexpr std::uint64_t kRolloutsPerCheck = 32;

bool isCancelled(const SearchOptions& options) {
    return options.cancel != nullptr && options.cancel->load();
}

// Number of halvings that reduce `count` candidates to one.
int halvingRounds(std::size_t count) {
    int rounds = 0;
    while (count > 1) {
        count = (count + 1) / 2;
        ++rounds;
    }
    return rounds;
}

} // namespace

SearchResult searchMove(const PlayoutState& position, const SearchOptions& options) {
    if (options.timeLimit.count() < 0) {
        throw std::invalid_argument("search: the time limit must not be negative");
    }
    if (options.timeLimit.count() == 0 && options.maxRollouts == 0) {
        throw std::invalid_argument("search: set a time limit or a rollout limit");
    }

    const Clock::time_point start = Clock::now();
    const bool timed = options.timeLimit.count() > 0;
    const Clock::time_point deadline = start + options.timeLimit;
    const std::shared_ptr<const Policy> rollout =
        options.rollout ? options.rollout : std::make_shared<GreedyPolicy>();

    SearchResult result;
    std::vector<MoveEstimate>& moves = result.moves;
    for (int i = 0; i < position.openEdgeCount(); ++i) {
        moves.push_back({position.openEdge(i), {}});
    }
    std::sort(moves.begin(), moves.end(), [](const MoveEstimate& left, const MoveEstimate& right) {
        return left.edgeId < right.edgeId;
    });

    if (isCancelled(options)) {
        result.cancelled = true;
        return result;
    }

    // The survivors are always the first `alive` entries of `moves`.
    std::size_t alive = moves.size();
    const int plannedRounds = halvingRounds(alive);
    for (int round = 0; round < plannedRounds; ++round) {
        const std::uint64_t roundsLeft = static_cast<std::uint64_t>(plannedRounds - round);

        std::uint64_t replicates = kUnlimited;
        if (options.maxRollouts > 0) {
            const std::uint64_t left =
                options.maxRollouts > result.rollouts ? options.maxRollouts - result.rollouts : 0;
            replicates = std::max<std::uint64_t>(1, left / roundsLeft / alive);
        }
        Clock::time_point roundEnd = deadline;
        if (timed) {
            const Clock::time_point now = Clock::now();
            if (now < deadline) {
                roundEnd = now + (deadline - now) / static_cast<Clock::rep>(roundsLeft);
            }
        }

        std::vector<int> candidates;
        candidates.reserve(alive);
        for (std::size_t i = 0; i < alive; ++i) {
            candidates.push_back(moves[i].edgeId);
        }
        // One trial is one rollout of every candidate, with a shared stream.
        const MoveEvaluationExperiment experiment(position, rollout, std::move(candidates));

        RunOptions run;
        run.trials = replicates;
        run.seed = streamSeed(options.seed, static_cast<std::uint64_t>(round));
        run.threads = options.threads;
        run.chunkSize = std::max<std::uint64_t>(1, kRolloutsPerCheck / alive);

        StopRule<MoveEvaluationStats> stop;
        if (timed || options.cancel != nullptr) {
            stop = [&options, timed, roundEnd](const MoveEvaluationStats&, std::uint64_t) {
                return isCancelled(options) || (timed && Clock::now() >= roundEnd);
            };
        }
        const auto outcome = mc::run(experiment, run, stop);

        // The experiment keeps its candidates sorted, the survivors may not be.
        for (std::size_t i = 0; i < experiment.candidates().size(); ++i) {
            const int edgeId = experiment.candidates()[i];
            const auto found = std::find_if(
                moves.begin(), moves.begin() + static_cast<std::ptrdiff_t>(alive),
                [edgeId](const MoveEstimate& move) { return move.edgeId == edgeId; });
            found->stats.wins.merge(outcome.total.moves[i].wins);
            found->stats.margin.merge(outcome.total.moves[i].margin);
        }
        result.rollouts += outcome.report.trials * alive;
        ++result.rounds;

        // Best survivors first; the tail beyond `alive` keeps its order.
        std::stable_sort(moves.begin(), moves.begin() + static_cast<std::ptrdiff_t>(alive),
                         [](const MoveEstimate& left, const MoveEstimate& right) {
                             return left.stats.margin.mean() > right.stats.margin.mean();
                         });

        if (isCancelled(options)) {
            result.cancelled = true;
            break;
        }
        if ((timed && Clock::now() >= deadline) ||
            (options.maxRollouts > 0 && result.rollouts >= options.maxRollouts)) {
            break;
        }
        alive = (alive + 1) / 2;
    }

    if (!moves.empty()) {
        result.edgeId = moves.front().edgeId;
    }
    result.seconds = std::chrono::duration<double>(Clock::now() - start).count();
    return result;
}

SearchResult searchMove(const Game& game, const SearchOptions& options) {
    const Topology topology(game.board());
    const PlayoutState position(topology, game);
    return searchMove(position, options);
}

SearchPolicy::SearchPolicy(std::uint64_t rolloutsPerMove, std::shared_ptr<const Policy> rollout)
    : rolloutsPerMove_(rolloutsPerMove),
      rollout_(rollout ? std::move(rollout) : std::make_shared<GreedyPolicy>()) {
    if (rolloutsPerMove_ == 0) {
        throw std::invalid_argument("policy: the search needs a positive rollout budget");
    }
}

std::string SearchPolicy::name() const {
    return "search:" + std::to_string(rolloutsPerMove_);
}

int SearchPolicy::choose(const PlayoutState& state, Rng& rng) const {
    SearchOptions options;
    options.maxRollouts = rolloutsPerMove_;
    options.threads = 1;
    options.seed = rng();
    options.rollout = rollout_;
    return searchMove(state, options).edgeId;
}

} // namespace cells::mc
