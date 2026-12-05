#include "cells/mc/experiments.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace cells::mc {
namespace {

void requirePolicies(const std::shared_ptr<const Policy>& a, const std::shared_ptr<const Policy>& b) {
    if (!a || !b) {
        throw std::invalid_argument("experiment: policies must not be null");
    }
}

// Finishes `state` with A and B in their seats and records the outcome.
void playMatch(PlayoutState& state,
               const Policy& a,
               const Policy& b,
               bool swapped,
               Rng& rng,
               MatchStats& out) {
    playToEnd(state, swapped ? b : a, swapped ? a : b, rng);
    const int seat1 = state.score(1) - state.score(2);
    const int forA = swapped ? -seat1 : seat1;
    out.seat1Wins.add(seat1 > 0);
    out.seat2Wins.add(seat1 < 0);
    out.aWins.add(forA > 0);
    out.bWins.add(forA < 0);
    out.seat1Margin.add(seat1);
    out.aMargin.add(forA);
}

} // namespace

void MatchStats::merge(const MatchStats& other) {
    seat1Wins.merge(other.seat1Wins);
    seat2Wins.merge(other.seat2Wins);
    aWins.merge(other.aWins);
    bWins.merge(other.bWins);
    seat1Margin.merge(other.seat1Margin);
    aMargin.merge(other.aMargin);
}

MatchExperiment::MatchExperiment(PlayoutState start,
                                 std::shared_ptr<const Policy> a,
                                 std::shared_ptr<const Policy> b,
                                 bool alternateSeats)
    : start_(std::move(start)), a_(std::move(a)), b_(std::move(b)), alternateSeats_(alternateSeats) {
    requirePolicies(a_, b_);
    if (!a_->usesEdgeSets() && !b_->usesEdgeSets()) {
        start_.trackEdgeSets(false); // makes the reset before every game cheaper
    }
}

void MatchExperiment::trial(std::uint64_t index,
                            Rng& rng,
                            Workspace& workspace,
                            Accumulator& out) const {
    workspace.state = start_;
    playMatch(workspace.state, *a_, *b_, alternateSeats_ && index % 2 != 0, rng, out);
}

StopRule<MatchStats> stopWhenWinRateKnown(double halfWidth, std::uint64_t minGames) {
    if (!(halfWidth > 0.0)) {
        throw std::invalid_argument("experiment: confidence half width must be positive");
    }
    return [halfWidth, minGames](const MatchStats& stats, std::uint64_t) {
        return stats.games() >= minGames && stats.aWins.wilson().halfWidth() <= halfWidth;
    };
}

void MoveEvaluationStats::merge(const MoveEvaluationStats& other) {
    if (moves.size() != other.moves.size()) {
        throw std::logic_error("experiment: merging evaluations of different positions");
    }
    for (std::size_t i = 0; i < moves.size(); ++i) {
        moves[i].wins.merge(other.moves[i].wins);
        moves[i].margin.merge(other.moves[i].margin);
    }
}

namespace {

std::vector<int> openEdgesOf(const PlayoutState& state) {
    std::vector<int> edges;
    edges.reserve(static_cast<std::size_t>(state.openEdgeCount()));
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        edges.push_back(state.openEdge(i));
    }
    return edges;
}

} // namespace

MoveEvaluationExperiment::MoveEvaluationExperiment(PlayoutState start,
                                                   std::shared_ptr<const Policy> rollout)
    : MoveEvaluationExperiment(start, std::move(rollout), openEdgesOf(start)) {}

MoveEvaluationExperiment::MoveEvaluationExperiment(PlayoutState start,
                                                   std::shared_ptr<const Policy> rollout,
                                                   std::vector<int> candidates)
    : start_(std::move(start)), rollout_(std::move(rollout)), candidates_(std::move(candidates)) {
    if (!rollout_) {
        throw std::invalid_argument("experiment: a rollout policy is required");
    }
    std::sort(candidates_.begin(), candidates_.end());
    candidates_.erase(std::unique(candidates_.begin(), candidates_.end()), candidates_.end());
    for (int edgeId : candidates_) {
        if (!start_.isOpen(edgeId)) {
            throw std::invalid_argument("experiment: candidate edge " + std::to_string(edgeId) +
                                        " is not open");
        }
    }
    if (!rollout_->usesEdgeSets()) {
        start_.trackEdgeSets(false);
    }
}

MoveEvaluationStats MoveEvaluationExperiment::makeAccumulator() const {
    MoveEvaluationStats stats;
    stats.moves.resize(candidates_.size());
    return stats;
}

void MoveEvaluationExperiment::trial(std::uint64_t,
                                     Rng& rng,
                                     Workspace& workspace,
                                     Accumulator& out) const {
    const int mover = start_.currentPlayer();
    // All candidates of one trial replay the same random stream.
    const Rng shared = rng;
    workspace.margins.clear();
    for (int candidate : candidates_) {
        workspace.state = start_;
        workspace.state.play(candidate);
        Rng stream = shared;
        if (!abort_) {
            playToEnd(workspace.state, *rollout_, *rollout_, stream);
        } else if (abort_() ||
                   !playToEnd(workspace.state, *rollout_, *rollout_, stream, abort_)) {
            return;
        }
        workspace.margins.push_back(workspace.state.score(mover) -
                                    workspace.state.score(3 - mover));
    }
    for (std::size_t i = 0; i < candidates_.size(); ++i) {
        out.moves[i].wins.add(workspace.margins[i] > 0);
        out.moves[i].margin.add(workspace.margins[i]);
    }
}

MoveRanking rankMoves(const PlayoutState& position,
                      std::shared_ptr<const Policy> rollout,
                      const RunOptions& options) {
    const MoveEvaluationExperiment experiment(position, std::move(rollout));
    MoveRanking ranking;
    if (experiment.candidates().empty()) {
        return ranking;
    }
    const auto result = run(experiment, options);
    ranking.report = result.report;
    ranking.moves.reserve(experiment.candidates().size());
    for (std::size_t i = 0; i < experiment.candidates().size(); ++i) {
        ranking.moves.push_back({experiment.candidates()[i], result.total.moves[i]});
    }
    std::stable_sort(ranking.moves.begin(), ranking.moves.end(),
                     [](const MoveEstimate& left, const MoveEstimate& right) {
                         return left.stats.margin.mean() > right.stats.margin.mean();
                     });
    return ranking;
}

void BoardEnsembleStats::merge(const BoardEnsembleStats& other) {
    cells.merge(other.cells);
    edges.merge(other.edges);
    collapsedEdges.merge(other.collapsedEdges);
    removedTriangleShare.merge(other.removedTriangleShare);
    totalScore.merge(other.totalScore);
    match.merge(other.match);
}

BoardEnsembleExperiment::BoardEnsembleExperiment(BoardOptions options,
                                                 std::shared_ptr<const Policy> a,
                                                 std::shared_ptr<const Policy> b,
                                                 bool alternateSeats)
    : options_(options), a_(std::move(a)), b_(std::move(b)), alternateSeats_(alternateSeats) {
    requirePolicies(a_, b_);
    const std::string error = validateBoardOptions(options_);
    if (!error.empty()) {
        throw std::invalid_argument("experiment: " + error);
    }
}

void BoardEnsembleExperiment::trial(std::uint64_t index,
                                    Rng& rng,
                                    Workspace&,
                                    Accumulator& out) const {
    BoardOptions options = options_;
    options.seed = rng();
    const Board board = buildBoard(options);

    out.cells.add(static_cast<double>(board.stats.cells));
    out.edges.add(static_cast<double>(board.stats.edges));
    out.collapsedEdges.add(static_cast<double>(board.stats.collapsedEdges));
    if (board.stats.triangles > 0) {
        out.removedTriangleShare.add(static_cast<double>(board.stats.removedTriangles) /
                                     static_cast<double>(board.stats.triangles));
    }

    const Topology topology(board);
    out.totalScore.add(topology.totalScore());
    PlayoutState state(topology);
    playMatch(state, *a_, *b_, alternateSeats_ && index % 2 != 0, rng, out.match);
}

} // namespace cells::mc
