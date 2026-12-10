// Headless tests of the Monte Carlo layer.
//
// The statistical checks use fixed seeds, so they are deterministic; their
// tolerances are five standard errors around exactly computed values.

#include "cells/core.hpp"
#include "cells/mc/engine.hpp"
#include "cells/mc/experiments.hpp"
#include "cells/mc/playout.hpp"
#include "cells/mc/policy.hpp"
#include "cells/mc/random.hpp"
#include "cells/mc/search.hpp"
#include "cells/mc/statistics.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace mc = cells::mc;

int gFailures = 0;
int gChecks = 0;

void check(bool condition, const std::string& message) {
    ++gChecks;
    if (!condition) {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void checkNear(double actual, double expected, double tolerance, const std::string& message) {
    check(std::abs(actual - expected) <= tolerance,
          message + " (actual=" + std::to_string(actual) + ", expected=" + std::to_string(expected) +
              ", tolerance=" + std::to_string(tolerance) + ")");
}

template <class Exception, class Function>
void checkThrows(Function&& function, const std::string& message) {
    bool threw = false;
    try {
        function();
    } catch (const Exception&) {
        threw = true;
    }
    check(threw, message);
}

// ---------------------------------------------------------------------------
// Random numbers and statistics

void testRandom() {
    // Published reference outputs of SplitMix64 and of xoshiro256** seeded
    // with it, both from seed 0.
    std::uint64_t state = 0;
    check(mc::splitMix64(state) == 0xe220a8397b1dcdafULL, "SplitMix64 reference value 1");
    check(mc::splitMix64(state) == 0x6e789e6aa1b965f4ULL, "SplitMix64 reference value 2");
    check(mc::splitMix64(state) == 0x06c45d188009454fULL, "SplitMix64 reference value 3");
    mc::Rng reference(0);
    check(reference() == 0x99ec5f36cb75f2b4ULL, "xoshiro256** reference value 1");
    check(reference() == 0xbf6e1f784956452aULL, "xoshiro256** reference value 2");

    check(mc::streamSeed(1, 0) != mc::streamSeed(1, 1), "Streams differ");
    check(mc::streamSeed(1, 0) != mc::streamSeed(2, 0), "Master seeds differ");

    mc::Rng rng(2024);
    const std::uint32_t bound = 7;
    const int draws = 70000;
    std::vector<int> histogram(bound, 0);
    bool inRange = true;
    for (int i = 0; i < draws; ++i) {
        const std::uint32_t value = rng.below(bound);
        inRange = inRange && value < bound;
        if (value < bound) {
            ++histogram[value];
        }
    }
    check(inRange, "below() stays under its bound");
    double chiSquare = 0.0;
    const double expected = static_cast<double>(draws) / bound;
    for (int count : histogram) {
        chiSquare += (count - expected) * (count - expected) / expected;
    }
    check(chiSquare < 22.46, "below() is uniform (chi-square, 6 dof, p=0.001)");
    check(rng.below(1) == 0, "below(1) is always 0");

    bool unit = true;
    for (int i = 0; i < 10000; ++i) {
        const double value = rng.uniform();
        unit = unit && value >= 0.0 && value < 1.0;
    }
    check(unit, "uniform() lies in [0, 1)");
}

void testStatistics() {
    mc::RunningStat all;
    mc::RunningStat left;
    mc::RunningStat right;
    mc::Rng rng(5);
    for (int i = 0; i < 1000; ++i) {
        const double value = rng.uniform() * 10.0 - 3.0;
        all.add(value);
        (i < 317 ? left : right).add(value);
    }
    left.merge(right);
    check(left.count() == all.count(), "Merged count");
    checkNear(left.mean(), all.mean(), 1e-12, "Merged mean");
    checkNear(left.variance(), all.variance(), 1e-10, "Merged variance");
    check(left.min() == all.min() && left.max() == all.max(), "Merged range");

    mc::RunningStat small;
    for (double value : {1.0, 2.0, 3.0, 4.0}) {
        small.add(value);
    }
    checkNear(small.mean(), 2.5, 1e-15, "Mean");
    checkNear(small.variance(), 5.0 / 3.0, 1e-15, "Sample variance");
    mc::RunningStat empty;
    small.merge(empty);
    empty.merge(small);
    check(empty.count() == 4 && small.count() == 4, "Merging with an empty estimator");

    mc::Proportion half;
    mc::Proportion none;
    for (int i = 0; i < 10; ++i) {
        half.add(i % 2 == 0);
        none.add(false);
    }
    checkNear(half.wilson().low, 0.2366, 5e-4, "Wilson lower bound");
    checkNear(half.wilson().high, 0.7634, 5e-4, "Wilson upper bound");
    check(none.wilson().low == 0.0 && none.wilson().high > 0.2, "Wilson interval at zero successes");
}

// ---------------------------------------------------------------------------
// Engine

// Records which trials ran, in merge order.
struct OrderExperiment {
    struct Accumulator {
        std::vector<std::uint64_t> indices;
        mc::RunningStat values;
        void merge(const Accumulator& other) {
            indices.insert(indices.end(), other.indices.begin(), other.indices.end());
            values.merge(other.values);
        }
    };
    struct Workspace {};

    std::uint64_t failAt = ~0ULL;
    bool jitter = false;

    Accumulator makeAccumulator() const { return {}; }
    Workspace makeWorkspace() const { return {}; }
    void trial(std::uint64_t index, mc::Rng& rng, Workspace&, Accumulator& out) const {
        if (index == failAt) {
            throw std::runtime_error("planned failure");
        }
        if (jitter && index % 97 == 0) {
            // Scramble the order in which chunks finish.
            std::this_thread::sleep_for(std::chrono::microseconds((index * 7919) % 1500));
        }
        out.indices.push_back(index);
        out.values.add(rng.uniform());
    }
};

bool isSequence(const std::vector<std::uint64_t>& indices, std::uint64_t length) {
    if (indices.size() != length) {
        return false;
    }
    for (std::uint64_t i = 0; i < length; ++i) {
        if (indices[static_cast<std::size_t>(i)] != i) {
            return false;
        }
    }
    return true;
}

void testEngine() {
    OrderExperiment experiment;
    experiment.jitter = true;
    mc::RunOptions options;
    options.trials = 5003;
    options.chunkSize = 32;
    options.seed = 99;

    options.threads = 1;
    const auto serial = mc::run(experiment, options);
    check(isSequence(serial.total.indices, options.trials), "Every trial runs once, in order");
    check(serial.report.trials == options.trials && !serial.report.stoppedEarly, "Full run report");
    for (unsigned threads : {2U, 3U, 8U, 0U}) {
        options.threads = threads;
        const auto parallel = mc::run(experiment, options);
        check(isSequence(parallel.total.indices, options.trials), "Chunks are merged in order");
        check(parallel.total.values.mean() == serial.total.values.mean() &&
                  parallel.total.values.variance() == serial.total.values.variance(),
              "Result is bit-identical for any thread count");
    }

    const mc::StopRule<OrderExperiment::Accumulator> afterThousand =
        [](const OrderExperiment::Accumulator&, std::uint64_t trials) { return trials >= 1000; };
    for (unsigned threads : {1U, 2U, 8U}) {
        options.threads = threads;
        const auto stopped = mc::run(experiment, options, afterThousand);
        check(stopped.report.stoppedEarly, "Stop rule ends the run");
        check(stopped.report.trials == 1024 && isSequence(stopped.total.indices, 1024),
              "Early stop happens at the same chunk for any thread count");
    }

    std::uint64_t calls = 0;
    const mc::StopRule<OrderExperiment::Accumulator> onlyAtEnd =
        [&](const OrderExperiment::Accumulator&, std::uint64_t trials) {
            ++calls;
            return trials == 5003;
        };
    const auto complete = mc::run(experiment, options, onlyAtEnd);
    check(!complete.report.stoppedEarly, "Stopping on the last chunk is not early");
    check(calls == (5003 + 31) / 32, "Stop rule is called once per merged chunk");

    options.trials = 0;
    const auto nothing = mc::run(experiment, options);
    check(nothing.report.trials == 0 && nothing.total.indices.empty(), "Zero trials");
    options.trials = 5;
    options.chunkSize = 1000;
    const auto tiny = mc::run(experiment, options);
    check(tiny.report.threads == 1 && isSequence(tiny.total.indices, 5), "Chunk larger than the run");

    options.trials = 5000;
    options.chunkSize = 16;
    experiment.failAt = 777;
    for (unsigned threads : {1U, 4U}) {
        options.threads = threads;
        checkThrows<std::runtime_error>([&] { mc::run(experiment, options); },
                                        "A failing trial surfaces in the caller");
    }
    experiment.failAt = ~0ULL;
    checkThrows<std::logic_error>(
        [&] {
            mc::run(experiment, options,
                    mc::StopRule<OrderExperiment::Accumulator>(
                        [](const OrderExperiment::Accumulator&, std::uint64_t) -> bool {
                            throw std::logic_error("planned failure");
                        }));
        },
        "A failing stop rule surfaces in the caller");
    options.chunkSize = 0;
    checkThrows<std::invalid_argument>([&] { mc::run(experiment, options); },
                                       "Zero chunk size is rejected");
}

// ---------------------------------------------------------------------------
// Playout state against the reference rules in cells::Game

// The incrementally maintained edge sets against a classification from scratch.
bool edgeSetsConsistent(const mc::PlayoutState& state) {
    std::set<int> capture;
    std::set<int> safe;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        const auto& edge = state.topology().incidence(edgeId);
        const int a = state.openEdgesAround(edge.cellA);
        const int b = state.openEdgesAround(edge.cellB);
        if (a == 1 || b == 1) {
            capture.insert(edgeId);
        } else if (a > 2 && b > 2) {
            safe.insert(edgeId);
        }
    }
    std::set<int> trackedCapture;
    std::set<int> trackedSafe;
    for (int i = 0; i < state.captureEdgeCount(); ++i) {
        trackedCapture.insert(state.captureEdge(i));
    }
    for (int i = 0; i < state.safeEdgeCount(); ++i) {
        trackedSafe.insert(state.safeEdge(i));
    }
    return trackedCapture == capture && trackedSafe == safe &&
           static_cast<int>(capture.size()) == state.captureEdgeCount() &&
           static_cast<int>(safe.size()) == state.safeEdgeCount();
}

bool sameState(const cells::Game& game, const mc::PlayoutState& state) {
    if (game.isOver() != state.isOver() || game.score(1) != state.score(1) ||
        game.score(2) != state.score(2) || game.remainingEdges() != state.openEdgeCount()) {
        return false;
    }
    if (!game.isOver() && game.currentPlayer() != state.currentPlayer()) {
        return false;
    }
    for (int cell = 0; cell < state.topology().cellCount(); ++cell) {
        if (game.cellClosed(cell) != state.cellClosed(cell) ||
            game.cellOwner(cell) != state.cellOwner(cell)) {
            return false;
        }
    }
    for (int edge = 0; edge < state.topology().edgeCount(); ++edge) {
        if (game.edgeConnected(edge) == state.isOpen(edge)) {
            return false;
        }
    }
    return !state.tracksEdgeSets() || edgeSetsConsistent(state);
}

// Plays both policies on `board` with the optimised state and with cells::Game
// side by side; the two must agree after every move.
void comparePlayouts(const cells::Board& board, std::uint64_t seed) {
    const mc::RandomPolicy random;
    const mc::GreedyPolicy greedy;
    const mc::Topology topology(board);
    for (const mc::Policy* policy :
         {static_cast<const mc::Policy*>(&random), static_cast<const mc::Policy*>(&greedy)}) {
        cells::Game game(board);
        mc::PlayoutState state(topology);
        mc::Rng rng(seed);
        bool same = sameState(game, state);
        int moves = 0;
        std::unique_ptr<mc::PlayoutState> forked;
        while (same && !state.isOver()) {
            if (moves == static_cast<int>(board.edges.size()) / 2) {
                forked = std::make_unique<mc::PlayoutState>(topology, game);
                same = sameState(game, *forked);
            }
            const int edge = policy->choose(state, rng);
            const int before = game.score(game.currentPlayer());
            const int player = game.currentPlayer();
            const cells::MoveResult result = game.play(edge);
            const int gained = state.play(edge);
            if (forked) {
                forked->play(edge);
                same = same && sameState(game, *forked);
            }
            same = same && result.status == cells::MoveStatus::Ok &&
                   gained == game.score(player) - before && sameState(game, state);
            ++moves;
        }
        check(same, "Playout state tracks cells::Game move by move");
        check(state.score(1) + state.score(2) <= topology.totalScore(),
              "Awarded points never exceed the board total");
        const mc::PlayoutState finished(topology, game);
        check(sameState(game, finished), "A finished game can be imported");
    }
}

void testPlayoutWithDeadCells() {
    // Cells without a playable edge start closed and are worth nothing: no move
    // ever touches them, and the playout must still agree with cells::Game.
    struct Shape {
        double width, height, radius, fraction;
        std::uint64_t seed;
    };
    int deadCells = 0;
    // A default board with two dead corner cells, phone boards (the larger
    // minimum edge) including one where the marking runs on to a neighbour, and
    // narrow or tiny boards where whole chains of cells are marked.
    for (const Shape& shape : {Shape{1000, 700, 48, 0.12, 9}, Shape{700, 1000, 100, 0.35, 1},
                               Shape{700, 1000, 100, 0.35, 34}, Shape{700, 1000, 100, 0.35, 177198},
                               Shape{700, 1000, 48, 0.35, 61}, Shape{60, 600, 50, 0.12, 1},
                               Shape{60, 600, 50, 0.35, 2}, Shape{90, 90, 40, 0.12, 1},
                               Shape{250, 180, 80, 0.12, 3}}) {
        cells::BoardOptions options;
        options.width = shape.width;
        options.height = shape.height;
        options.minDistance = shape.radius;
        options.minEdgeFraction = shape.fraction;
        options.seed = shape.seed;
        const cells::Board board = cells::buildBoard(options);
        int boardTotal = 0;
        for (const cells::Cell& cell : board.cells) {
            deadCells += cell.dead() ? 1 : 0;
            boardTotal += cell.score;
        }
        const mc::Topology topology(board);
        check(topology.totalScore() == boardTotal, "The topology counts the cell scores");
        comparePlayouts(board, shape.seed);

        // Played to the end, everything that can be won is won.
        mc::PlayoutState state(topology);
        mc::Rng rng(shape.seed);
        const mc::RandomPolicy random;
        while (!state.isOver()) {
            state.play(random.choose(state, rng));
        }
        check(state.score(1) + state.score(2) == topology.totalScore(),
              "A finished playout awards every point that exists");
    }
    check(deadCells > 0, "The boards really contained dead cells");
}

void testPlayoutMatchesGame() {
    struct Shape {
        double width, height, radius;
    };
    const Shape shapes[] = {{1000, 700, 48}, {760, 520, 50}, {2448, 107, 96}, {300, 200, 70},
                            {100, 80, 1000}};
    for (const Shape& shape : shapes) {
        for (std::uint64_t seed : {1ULL, 7ULL, 2024ULL}) {
            cells::BoardOptions options;
            options.width = shape.width;
            options.height = shape.height;
            options.minDistance = shape.radius;
            options.seed = seed;
            const cells::Board board = cells::buildBoard(options);
            comparePlayouts(board, seed);
        }
    }

    cells::BoardOptions options;
    const cells::Board board = cells::buildBoard(options);
    const mc::Topology topology(board);
    mc::PlayoutState state(topology);
    state.play(0);
    checkThrows<std::invalid_argument>([&] { state.play(0); }, "A connected edge is rejected");
    checkThrows<std::invalid_argument>([&] { state.play(-1); }, "A negative edge id is rejected");
    checkThrows<std::invalid_argument>([&] { state.play(topology.edgeCount()); },
                                       "An out-of-range edge id is rejected");
    cells::Board broken = board;
    broken.edges[0].cellB = broken.edges[0].cellA;
    checkThrows<std::invalid_argument>([&] { const mc::Topology bad(broken); },
                                       "An inconsistent board is rejected");
}

// Every edge the greedy heuristic may pick, worked out from first principles.
std::set<int> greedyChoices(const mc::PlayoutState& state) {
    std::set<int> best;
    long long bestRank = 0;
    for (int i = 0; i < state.openEdgeCount(); ++i) {
        const int edgeId = state.openEdge(i);
        const auto& edge = state.topology().incidence(edgeId);
        long long gain = 0;
        long long exposed = 0;
        for (int cell : {edge.cellA, edge.cellB}) {
            const int left = state.openEdgesAround(cell);
            gain += left == 1 ? state.topology().cellScore(cell) : 0;
            exposed += left == 2 ? state.topology().cellScore(cell) : 0;
        }
        // Captures beat safe moves, safe moves beat sacrifices.
        const long long rank = gain > 0 ? 2000000 + gain : exposed == 0 ? 1000000 : -exposed;
        if (best.empty() || rank > bestRank) {
            best.clear();
            bestRank = rank;
        }
        if (rank == bestRank) {
            best.insert(edgeId);
        }
    }
    return best;
}

void testEdgeSets() {
    cells::BoardOptions options;
    options.width = 420.0;
    options.height = 300.0;
    options.seed = 99;
    const cells::Board board = cells::buildBoard(options);
    const mc::Topology topology(board);
    const mc::GreedyPolicy greedy;
    const mc::RandomPolicy random;

    bool onlyBest = true;
    bool uniform = true;
    bool toggles = true;
    mc::PlayoutState state(topology);
    mc::Rng rng(8);
    int step = 0;
    while (!state.isOver()) {
        if (step % 4 == 0) {
            const std::set<int> expected = greedyChoices(state);
            const int draws = 200 * static_cast<int>(expected.size());
            std::map<int, int> seen;
            for (int i = 0; i < draws; ++i) {
                ++seen[greedy.choose(state, rng)];
            }
            for (const auto& [edge, count] : seen) {
                onlyBest = onlyBest && expected.count(edge) == 1;
                // 200 expected per edge, standard deviation about 14.
                uniform = uniform && count > 120 && count < 290;
            }
            uniform = uniform && seen.size() == expected.size();

            mc::PlayoutState copy = state;
            copy.trackEdgeSets(false);
            toggles = toggles && copy.captureEdgeCount() == 0 && copy.safeEdgeCount() == 0;
            copy.play(copy.openEdge(0));
            copy.trackEdgeSets(true);
            toggles = toggles && edgeSetsConsistent(copy);

            mc::PlayoutState finished = state;
            mc::playToEnd(finished, random, random, rng);
            toggles = toggles && finished.tracksEdgeSets() && edgeSetsConsistent(finished) &&
                      finished.isOver();
        }
        state.play(random.choose(state, rng));
        ++step;
    }
    check(onlyBest, "Greedy only picks edges of the best class");
    check(uniform, "Greedy breaks ties uniformly");
    check(toggles, "Edge tracking can be switched off and on again");
}

// ---------------------------------------------------------------------------
// Exact solution of a small board under uniform random play

using Distribution = std::map<int, double>; // final margin of the mover -> probability

// Exact distribution of the remaining score margin, seen by the player to move
// when exactly the edges in `mask` are connected.
class ExactRandomPlay {
public:
    explicit ExactRandomPlay(const mc::Topology& topology) : topology_(topology) {}

    const Distribution& from(unsigned mask) {
        const auto found = memo_.find(mask);
        if (found != memo_.end()) {
            return found->second;
        }
        Distribution result;
        int open = 0;
        for (int edge = 0; edge < topology_.edgeCount(); ++edge) {
            open += (mask >> edge) & 1U ? 0 : 1;
        }
        if (open == 0) {
            result[0] = 1.0;
        }
        for (int edge = 0; edge < topology_.edgeCount(); ++edge) {
            if ((mask >> edge) & 1U) {
                continue;
            }
            for (const auto& [margin, probability] : after(mask, edge)) {
                result[margin] += probability / open;
            }
        }
        return memo_.emplace(mask, std::move(result)).first->second;
    }

    // Distribution for the mover of `mask` when `edge` is played next.
    Distribution after(unsigned mask, int edge) {
        const unsigned next = mask | (1U << edge);
        const auto& incident = topology_.incidence(edge);
        int gain = 0;
        for (int cell : {incident.cellA, incident.cellB}) {
            if (closed(cell, next)) {
                gain += topology_.cellScore(cell);
            }
        }
        Distribution result;
        for (const auto& [margin, probability] : from(next)) {
            result[gain > 0 ? gain + margin : -margin] += probability;
        }
        return result;
    }

private:
    const mc::Topology& topology_;
    std::map<unsigned, Distribution> memo_;

    bool closed(int cell, unsigned mask) const {
        for (int edge = 0; edge < topology_.edgeCount(); ++edge) {
            const auto& incident = topology_.incidence(edge);
            if ((incident.cellA == cell || incident.cellB == cell) && !((mask >> edge) & 1U)) {
                return false;
            }
        }
        return true;
    }
};

double meanOf(const Distribution& distribution) {
    double mean = 0.0;
    for (const auto& [margin, probability] : distribution) {
        mean += margin * probability;
    }
    return mean;
}

double winOf(const Distribution& distribution) {
    double win = 0.0;
    for (const auto& [margin, probability] : distribution) {
        win += margin > 0 ? probability : 0.0;
    }
    return win;
}

cells::Board smallBoard() {
    cells::BoardOptions options;
    options.width = 240.0;
    options.height = 180.0;
    options.minDistance = 70.0;
    // Searched rather than hard coded: board generation uses standard library
    // distributions, so a seed does not give the same board everywhere.
    for (std::uint64_t seed = 1; seed < 500; ++seed) {
        options.seed = seed;
        cells::Board board = cells::buildBoard(options);
        if (board.edges.size() >= 9 && board.edges.size() <= 13) {
            return board;
        }
    }
    throw std::runtime_error("no small board found");
}

void testAgainstExactSolution() {
    const cells::Board board = smallBoard();
    const mc::Topology topology(board);
    ExactRandomPlay exact(topology);
    const Distribution opening = exact.from(0);

    const auto random = std::make_shared<mc::RandomPolicy>();
    const mc::MatchExperiment match(mc::PlayoutState(topology), random, random);
    mc::RunOptions options;
    options.trials = 200000;
    options.seed = 11;
    const auto result = mc::run(match, options);
    const double p = winOf(opening);
    checkNear(result.total.seat1Wins.estimate(), p,
              5.0 * std::sqrt(p * (1.0 - p) / static_cast<double>(options.trials)) + 1e-12,
              "Estimated win probability matches the exact value");
    checkNear(result.total.seat1Margin.mean(), meanOf(opening),
              5.0 * result.total.seat1Margin.standardError() + 1e-12,
              "Estimated mean margin matches the exact value");

    options.trials = 40000;
    const mc::MoveRanking ranking = mc::rankMoves(mc::PlayoutState(topology), random, options);
    check(ranking.moves.size() == board.edges.size(), "Every open edge is evaluated");
    for (std::size_t i = 0; i < ranking.moves.size(); ++i) {
        const mc::MoveEstimate& move = ranking.moves[i];
        check(move.stats.margin.count() == options.trials, "One rollout per edge and trial");
        const Distribution truth = exact.after(0, move.edgeId);
        checkNear(move.stats.margin.mean(), meanOf(truth),
                  5.0 * move.stats.margin.standardError() + 1e-12,
                  "Estimated move value matches the exact value");
        check(i == 0 || ranking.moves[i - 1].stats.margin.mean() >= move.stats.margin.mean(),
              "Moves are ranked by mean margin");
    }

    // With many rollouts flat Monte Carlo must pick a (nearly) best edge.
    double best = -1e300;
    for (int edge = 0; edge < topology.edgeCount(); ++edge) {
        best = std::max(best, meanOf(exact.after(0, edge)));
    }
    const mc::FlatMonteCarloPolicy flat(20000, random);
    mc::Rng rng(3);
    const int chosen = flat.choose(mc::PlayoutState(topology), rng);
    check(meanOf(exact.after(0, chosen)) >= best - 0.5,
          "Flat Monte Carlo picks a near-optimal edge against random play");
}

// ---------------------------------------------------------------------------
// Policies and experiments

void testPolicies() {
    cells::BoardOptions options;
    options.width = 600.0;
    options.height = 420.0;
    options.seed = 12345;
    const cells::Board board = cells::buildBoard(options);
    const mc::Topology topology(board);
    const mc::GreedyPolicy greedy;
    const mc::RandomPolicy random;

    bool captures = true;
    bool staysSafe = true;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        mc::PlayoutState state(topology);
        mc::Rng rng(seed);
        while (!state.isOver()) {
            bool canCapture = false;
            bool canStaySafe = false;
            for (int i = 0; i < state.openEdgeCount(); ++i) {
                const auto& edge = topology.incidence(state.openEdge(i));
                const int a = state.openEdgesAround(edge.cellA);
                const int b = state.openEdgesAround(edge.cellB);
                canCapture = canCapture || a == 1 || b == 1;
                canStaySafe = canStaySafe || (a > 2 && b > 2);
            }
            const auto& choice = topology.incidence(greedy.choose(state, rng));
            const int a = state.openEdgesAround(choice.cellA);
            const int b = state.openEdgesAround(choice.cellB);
            if (canCapture) {
                captures = captures && (a == 1 || b == 1);
            } else if (canStaySafe) {
                staysSafe = staysSafe && a > 2 && b > 2;
            }
            state.play(random.choose(state, rng));
        }
    }
    check(captures, "Greedy always captures when it can");
    check(staysSafe, "Greedy plays a safe edge when there is nothing to capture");

    check(mc::makePolicy("random")->name() == "random", "Parse random");
    check(mc::makePolicy("greedy")->name() == "greedy", "Parse greedy");
    check(mc::makePolicy("mc:8")->name() == "mc:8", "Parse flat Monte Carlo");
    check(mc::makePolicy("mc-greedy:3")->name() == "mc-greedy:3", "Parse greedy rollouts");
    check(mc::makePolicy("search:500")->name() == "search:500", "Parse the search policy");
    for (const char* bad : {"", "mc", "mc:", "mc:0", "mc:-1", "mc:x", "mc:99999999999", "best",
                            "search", "search:0", "search:99999999"}) {
        checkThrows<std::invalid_argument>([&] { mc::makePolicy(bad); },
                                           std::string("Bad policy is rejected: ") + bad);
    }
}

void testExperiments() {
    cells::BoardOptions options;
    options.width = 420.0;
    options.height = 300.0;
    options.seed = 12345;
    const cells::Board board = cells::buildBoard(options);
    const mc::Topology topology(board);
    const auto greedy = mc::makePolicy("greedy");
    const auto random = mc::makePolicy("random");

    mc::RunOptions run;
    run.trials = 2000;
    run.seed = 4;
    const mc::MatchExperiment match(mc::PlayoutState(topology), greedy, random, true);
    run.threads = 1;
    const auto serial = mc::run(match, run);
    run.threads = 4;
    const auto parallel = mc::run(match, run);
    check(serial.total.aWins.successes() == parallel.total.aWins.successes() &&
              serial.total.aMargin.mean() == parallel.total.aMargin.mean(),
          "Match results are bit-identical across thread counts");
    check(serial.total.games() == run.trials, "All games are counted");
    check(serial.total.aWins.successes() + serial.total.bWins.successes() + serial.total.draws() ==
              run.trials,
          "Wins and draws add up");
    check(serial.total.aWins.estimate() > 0.9, "Greedy clearly beats random play");

    run.trials = 100000;
    const auto stopped = mc::run(match, run, mc::stopWhenWinRateKnown(0.02));
    check(stopped.report.stoppedEarly && stopped.total.games() >= 200 &&
              stopped.total.aWins.wilson().halfWidth() <= 0.02,
          "Match stops once the win rate is known precisely enough");
    checkThrows<std::invalid_argument>([] { mc::stopWhenWinRateKnown(0.0); },
                                       "A zero target width is rejected");

    run.trials = 100;
    const mc::MatchExperiment flat(mc::PlayoutState(topology), mc::makePolicy("mc:16"), random, true);
    check(mc::run(flat, run).total.aWins.estimate() > 0.6, "Flat Monte Carlo beats random play");

    mc::PlayoutState finished(topology);
    mc::Rng rng(1);
    mc::playToEnd(finished, *random, *random, rng);
    check(mc::rankMoves(finished, random, run).moves.empty(), "Nothing to rank after the game");

    const mc::BoardEnsembleExperiment ensemble(options, greedy, random, true);
    run.trials = 200;
    run.chunkSize = 8;
    run.threads = 1;
    const auto one = mc::run(ensemble, run);
    run.threads = 4;
    const auto four = mc::run(ensemble, run);
    check(one.total.edges.mean() == four.total.edges.mean() &&
              one.total.match.aMargin.mean() == four.total.match.aMargin.mean(),
          "Board ensemble is bit-identical across thread counts");
    check(one.total.cells.count() == 200 && one.total.match.games() == 200,
          "One board and one game per trial");
    check(one.total.edges.max() > one.total.edges.min(), "The ensemble samples different boards");

    cells::BoardOptions invalid = options;
    invalid.width = -1.0;
    checkThrows<std::invalid_argument>(
        [&] { const mc::BoardEnsembleExperiment bad(invalid, greedy, random); },
        "Invalid board options are rejected up front");
}

// ---------------------------------------------------------------------------
// Search

void testSearch() {
    const auto random = std::make_shared<mc::RandomPolicy>();
    {
        // Against the exact solution of a small board.
        const cells::Board board = smallBoard();
        const mc::Topology topology(board);
        ExactRandomPlay exact(topology);
        double best = -1e300;
        for (int edge = 0; edge < topology.edgeCount(); ++edge) {
            best = std::max(best, meanOf(exact.after(0, edge)));
        }
        mc::SearchOptions options;
        options.maxRollouts = 200000;
        options.rollout = random;
        const mc::SearchResult result = mc::searchMove(mc::PlayoutState(topology), options);
        check(meanOf(exact.after(0, result.edgeId)) >= best - 0.5,
              "The search finds a near-optimal edge against random play");
        check(result.moves.size() == board.edges.size() &&
                  result.moves.front().edgeId == result.edgeId,
              "Every edge is reported, the chosen one first");
        std::uint64_t counted = 0;
        for (const mc::MoveEstimate& move : result.moves) {
            counted += move.stats.margin.count();
        }
        check(counted == result.rollouts, "The rollout count matches the statistics");
        check(result.moves.front().stats.margin.count() > result.moves.back().stats.margin.count(),
              "Promising edges receive more rollouts");
    }

    cells::BoardOptions boardOptions;
    boardOptions.width = 420.0;
    boardOptions.height = 300.0;
    boardOptions.seed = 12345;
    const cells::Board board = cells::buildBoard(boardOptions);
    const mc::Topology topology(board);

    mc::SearchOptions options;
    options.maxRollouts = 3000;
    options.seed = 17;
    options.threads = 1;
    const mc::SearchResult serial = mc::searchMove(mc::PlayoutState(topology), options);
    bool identical = true;
    for (unsigned threads : {2U, 4U}) {
        options.threads = threads;
        const mc::SearchResult parallel = mc::searchMove(mc::PlayoutState(topology), options);
        identical = identical && parallel.edgeId == serial.edgeId &&
                    parallel.rollouts == serial.rollouts && parallel.rounds == serial.rounds;
        for (std::size_t i = 0; identical && i < serial.moves.size(); ++i) {
            identical = parallel.moves[i].edgeId == serial.moves[i].edgeId &&
                        parallel.moves[i].stats.margin.mean() == serial.moves[i].stats.margin.mean();
        }
    }
    check(identical, "A rollout-limited search does not depend on the thread count");
    check(serial.rollouts <= options.maxRollouts + board.edges.size() &&
              serial.rollouts > options.maxRollouts / 2,
          "The rollout budget is respected");

    options.maxRollouts = 1;
    const mc::SearchResult tiny = mc::searchMove(mc::PlayoutState(topology), options);
    check(tiny.edgeId >= 0 && tiny.rollouts == board.edges.size() && tiny.rounds == 1,
          "A tiny budget still looks at every edge once");

    // Time limit and cancellation. The bounds are generous so that slow,
    // instrumented builds pass.
    options = {};
    options.timeLimit = std::chrono::milliseconds(200);
    const mc::SearchResult timed = mc::searchMove(mc::PlayoutState(topology), options);
    check(timed.edgeId >= 0 && !timed.cancelled && timed.seconds < 5.0, "The time limit holds");

    std::atomic<bool> cancel{true};
    options.cancel = &cancel;
    options.timeLimit = std::chrono::minutes(10);
    const mc::SearchResult before = mc::searchMove(mc::PlayoutState(topology), options);
    check(before.cancelled && before.edgeId == -1 && before.rollouts == 0,
          "A search cancelled up front does nothing");
    cancel = false;
    std::thread canceller([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        cancel = true;
    });
    const mc::SearchResult during = mc::searchMove(mc::PlayoutState(topology), options);
    canceller.join();
    check(during.cancelled && during.edgeId >= 0 && during.seconds < 10.0,
          "Cancelling from another thread ends the search with a move");

    checkThrows<std::invalid_argument>(
        [&] { mc::searchMove(mc::PlayoutState(topology), mc::SearchOptions{}); },
        "A search without any budget is rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            const mc::MoveEvaluationExperiment bad(mc::PlayoutState(topology), random, {-1});
        },
        "A candidate that is not an open edge is rejected");

    // Positions imported from a running game, down to its end.
    cells::Game game(board);
    options = {};
    options.maxRollouts = 200;
    bool legal = true;
    while (!game.isOver()) {
        const mc::SearchResult result = mc::searchMove(game, options);
        const bool forced = game.remainingEdges() == 1;
        legal = legal && result.edgeId >= 0 && !game.edgeConnected(result.edgeId) &&
                (!forced || result.rollouts == 0);
        if (!legal) {
            break;
        }
        game.play(result.edgeId);
    }
    check(legal, "The search plays a whole cells::Game with legal moves");
    check(mc::searchMove(game, options).edgeId == -1, "Nothing to search after the game");

    const mc::MatchExperiment match(mc::PlayoutState(topology), mc::makePolicy("search:500"),
                                    mc::makePolicy("greedy"), true);
    mc::RunOptions run;
    run.trials = 40;
    run.chunkSize = 4;
    check(mc::run(match, run).total.aWins.estimate() > 0.85, "The search clearly beats greedy");
}

// Searches that run out of time or are cancelled in the middle of a trial.
void testInterruption() {
    cells::BoardOptions options;
    options.seed = 12345;
    const cells::Board board = cells::buildBoard(options);
    const mc::Topology topology(board);
    const mc::PlayoutState opening(topology);
    const mc::GreedyPolicy greedy;

    // The abortable playout is the plain one as long as nobody aborts.
    mc::PlayoutState plain = opening;
    mc::PlayoutState polled = opening;
    mc::Rng a(7);
    mc::Rng b(7);
    int polls = 0;
    mc::playToEnd(plain, greedy, greedy, a);
    const bool finished = mc::playToEnd(polled, greedy, greedy, b, [&polls] {
        ++polls;
        return false;
    });
    check(finished && polls > 1 && plain.score(1) == polled.score(1) &&
              plain.score(2) == polled.score(2) && a() == b(),
          "An abort check that never fires changes nothing");

    mc::PlayoutState cut = opening;
    polls = 0;
    const bool completed = mc::playToEnd(cut, greedy, greedy, b, [&polls] { return ++polls > 2; });
    check(!completed && !cut.isOver() && cut.openEdgeCount() < opening.openEdgeCount() &&
              cut.tracksEdgeSets() == opening.tracksEdgeSets(),
          "An aborted playout stops early and restores the tracking mode");

    // A trial interrupted half way adds nothing to any candidate.
    mc::MoveEvaluationExperiment experiment(opening, std::make_shared<mc::GreedyPolicy>());
    std::atomic<int> calls{0};
    const int limit = static_cast<int>(experiment.candidates().size()) * 40;
    experiment.setAbortCheck([&calls, limit] { return ++calls > limit; });
    mc::RunOptions run;
    run.trials = 1000;
    run.chunkSize = 1;
    run.threads = 1;
    const auto outcome = mc::run(experiment, run, mc::StopRule<mc::MoveEvaluationStats>(
        [&calls, limit](const mc::MoveEvaluationStats&, std::uint64_t) { return calls > limit; }));
    const std::uint64_t first = outcome.total.moves.front().wins.trials();
    bool equal = true;
    for (const mc::MoveStats& move : outcome.total.moves) {
        equal = equal && move.wins.trials() == first && move.margin.count() == first;
    }
    check(equal && first > 0 && first < outcome.report.trials,
          "An interrupted trial leaves all candidates with the same count");

    // A cancel flag that is never raised does not alter a rollout-limited search.
    mc::SearchOptions search;
    search.maxRollouts = 5000;
    search.threads = 2;
    const mc::SearchResult reference = mc::searchMove(opening, search);
    std::atomic<bool> cancel{false};
    search.cancel = &cancel;
    const mc::SearchResult watched = mc::searchMove(opening, search);
    check(watched.edgeId == reference.edgeId && watched.rollouts == reference.rollouts &&
              watched.moves.front().stats.margin.mean() ==
                  reference.moves.front().stats.margin.mean(),
          "An unused cancel flag changes nothing");

    // A board on which a single round takes far longer than the budget.
    options.minDistance = 10.0;
    const cells::Board large = cells::buildBoard(options);
    const mc::Topology largeTopology(large);
    const mc::PlayoutState position(largeTopology);
    auto isSafe = [&position](int edgeId) {
        for (int i = 0; i < position.safeEdgeCount(); ++i) {
            if (position.safeEdge(i) == edgeId) {
                return true;
            }
        }
        return false;
    };

    search = {};
    search.timeLimit = std::chrono::milliseconds(50);
    const mc::SearchResult rushed = mc::searchMove(position, search);
    check(rushed.seconds < 5.0, "The time limit holds on a large board");
    check(rushed.rollouts == 0 && rushed.rounds == 0 && !rushed.cancelled,
          "No complete trial fits into a tiny budget on a large board");
    check(isSafe(rushed.edgeId) && rushed.moves.front().edgeId == rushed.edgeId &&
              rushed.moves.size() == large.edges.size(),
          "Without any rollout the search falls back to the greedy rule");

    search.timeLimit = std::chrono::minutes(10);
    search.cancel = &cancel;
    std::chrono::steady_clock::time_point raised;
    std::thread canceller([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        raised = std::chrono::steady_clock::now();
        cancel = true;
    });
    const mc::SearchResult stopped = mc::searchMove(position, search);
    const auto returned = std::chrono::steady_clock::now();
    canceller.join();
    check(stopped.cancelled && returned - raised < std::chrono::seconds(3),
          "Cancelling takes effect in the middle of a trial");
}

} // namespace

int main() {
    try {
        testRandom();
        testStatistics();
        testEngine();
        testPlayoutMatchesGame();
        testPlayoutWithDeadCells();
        testEdgeSets();
        testAgainstExactSolution();
        testPolicies();
        testExperiments();
        testSearch();
        testInterruption();
    } catch (const std::exception& error) {
        ++gFailures;
        std::cerr << "UNCAUGHT EXCEPTION: " << error.what() << '\n';
    }

    std::cout << gChecks << " checks, " << gFailures << " failures\n";
    return gFailures == 0 ? 0 : 1;
}
