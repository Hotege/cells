#include "cells/mc/search.hpp"

#include <algorithm>
#include <numeric>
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
// A timed search lets the trials in progress finish if that overruns the limit
// by no more than half of it, or by this much for very short limits.
constexpr std::chrono::milliseconds kMinGrace{100};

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
    const Clock::time_point abandon = deadline + std::max(options.timeLimit / 2, kMinGrace);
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
        MoveEvaluationExperiment experiment(position, rollout, std::move(candidates));

        RunOptions run;
        run.trials = replicates;
        run.seed = streamSeed(options.seed, static_cast<std::uint64_t>(round));
        run.threads = options.threads;
        run.chunkSize = std::max<std::uint64_t>(1, kRolloutsPerCheck / alive);

        StopRule<MoveEvaluationStats> stop;
        std::atomic<bool> roundOver{false};
        if (timed || options.cancel != nullptr) {
            stop = [&options, &roundOver, timed, roundEnd](const MoveEvaluationStats&,
                                                           std::uint64_t) {
                const bool done = isCancelled(options) || (timed && Clock::now() >= roundEnd);
                if (done) {
                    roundOver = true; // the trials still running would be discarded
                }
                return done;
            };
            // On a large board one trial can take far longer than a whole
            // round, so trials must be interruptible as well.
            experiment.setAbortCheck([&options, &roundOver, timed, abandon] {
                return roundOver.load() || isCancelled(options) ||
                       (timed && Clock::now() >= abandon);
            });
        }
        const auto outcome = mc::run(experiment, run, stop);

        // Interrupted trials add nothing; every candidate has the same count.
        const std::uint64_t completed = outcome.total.moves.front().wins.trials();

        // The experiment keeps its candidates sorted by edge id, the survivors
        // are ordered by merit.
        std::vector<std::size_t> byEdge(alive);
        std::iota(byEdge.begin(), byEdge.end(), std::size_t{0});
        std::sort(byEdge.begin(), byEdge.end(), [&moves](std::size_t left, std::size_t right) {
            return moves[left].edgeId < moves[right].edgeId;
        });
        for (std::size_t i = 0; i < alive; ++i) {
            MoveStats& stats = moves[byEdge[i]].stats;
            stats.wins.merge(outcome.total.moves[i].wins);
            stats.margin.merge(outcome.total.moves[i].margin);
        }
        result.rollouts += completed * alive;
        if (completed > 0) {
            ++result.rounds;
        }

        // Best survivors first; the tail beyond `alive` keeps its order.
        std::stable_sort(moves.begin(), moves.begin() + static_cast<std::ptrdiff_t>(alive),
                         [](const MoveEstimate& left, const MoveEstimate& right) {
                             return left.stats.margin.mean() > right.stats.margin.mean();
                         });

        if (isCancelled(options)) {
            result.cancelled = true;
            break;
        }
        if (completed == 0 || (timed && Clock::now() >= deadline) ||
            (options.maxRollouts > 0 && result.rollouts >= options.maxRollouts)) {
            break;
        }
        alive = (alive + 1) / 2;
    }

    // Not even one rollout of every edge was completed (a huge board, or an
    // early cancel): there is nothing to rank by, so fall back to the greedy
    // rule instead of returning an arbitrary edge.
    if (result.rollouts == 0 && moves.size() > 1) {
        PlayoutState state = position;
        state.trackEdgeSets(true);
        Rng rng(options.seed);
        const int edgeId = GreedyPolicy().choose(state, rng);
        const auto chosen =
            std::find_if(moves.begin(), moves.end(),
                         [edgeId](const MoveEstimate& move) { return move.edgeId == edgeId; });
        std::rotate(moves.begin(), chosen, chosen + 1);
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
