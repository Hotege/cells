// Command-line front end of the Monte Carlo layer.

#include "cells/core.hpp"
#include "cells/mc/experiments.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace mc = cells::mc;

// Stream reserved for building the starting position; trial streams count up
// from zero and never get here.
constexpr std::uint64_t kPositionStream = std::numeric_limits<std::uint64_t>::max();

struct Arguments {
    std::string command;
    cells::BoardOptions board;
    mc::RunOptions run;
    std::string a = "greedy";
    std::string b = "random";
    std::string rollout = "random";
    bool swapSeats = false;
    std::uint64_t after = 0;
    std::uint64_t top = 10;
    double targetCi = 0.0; // 0 = run all trials
};

std::uint64_t parseUnsigned(const std::string& text,
                            const std::string& option,
                            std::uint64_t minimum,
                            std::uint64_t maximum) {
    const bool digits = !text.empty() &&
                        text.find_first_not_of("0123456789") == std::string::npos;
    try {
        if (digits) {
            const std::uint64_t value = std::stoull(text);
            if (value >= minimum && value <= maximum) {
                return value;
            }
        }
    } catch (const std::out_of_range&) {
        // reported below
    }
    throw std::runtime_error("invalid value for " + option + ": " + text);
}

double parseDouble(const std::string& text, const std::string& option) {
    try {
        std::size_t consumed = 0;
        const double value = std::stod(text, &consumed);
        if (consumed != text.size() || !std::isfinite(value)) {
            throw std::invalid_argument("invalid number");
        }
        return value;
    } catch (const std::exception&) {
        throw std::runtime_error("invalid value for " + option + ": " + text);
    }
}

void printUsage() {
    std::cout
        << "Usage: cells_sim <command> [options]\n"
        << "\nCommands:\n"
        << "  match    play many games between two policies on one board\n"
        << "  moves    estimate the value of every open edge in a position\n"
        << "  boards   sample random boards, aggregate geometry and outcomes\n"
        << "\nBoard options (all commands):\n"
        << "  --width <w> --height <h> --radius <r> --attempts <k> --max-score <n>\n"
        << "  --seed <integer>     board seed (not used by 'boards')\n"
        << "\nSimulation options (all commands):\n"
        << "  --trials <count>     games (match), rollouts per edge (moves) or\n"
        << "                       boards (boards); defaults 10000 / 1000 / 1000\n"
        << "  --mc-seed <integer>  simulation seed (default 1)\n"
        << "  --threads <count>    worker threads, 0 = all (default 0)\n"
        << "  --chunk <count>      trials per work unit (default 64, moves: 16)\n"
        << "\nmatch and boards:\n"
        << "  --a <policy>         default greedy\n"
        << "  --b <policy>         default random\n"
        << "  --swap-seats         swap seats every other game (default: A is player 1)\n"
        << "\nmatch only:\n"
        << "  --target-ci <x>      stop once A's win rate is known to +-x (95%)\n"
        << "\nmoves only:\n"
        << "  --rollout <policy>   default random\n"
        << "  --top <count>        edges to print (default 10)\n"
        << "\nmatch and moves:\n"
        << "  --after <count>      play this many random moves before simulating\n"
        << "\nPolicies: random, greedy, mc:<rollouts>, mc-greedy:<rollouts>\n";
}

Arguments parseArguments(int argc, char** argv) {
    Arguments args;
    if (argc < 2) {
        throw std::runtime_error("missing command; try --help");
    }
    args.command = argv[1];
    if (args.command == "--help" || args.command == "-h" || args.command == "help") {
        printUsage();
        std::exit(0);
    }
    const bool match = args.command == "match";
    const bool moves = args.command == "moves";
    const bool boards = args.command == "boards";
    if (!match && !moves && !boards) {
        throw std::runtime_error("unknown command: " + args.command);
    }
    args.run.trials = match ? 10000 : 1000;
    args.run.chunkSize = moves ? 16 : 64;

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error("missing value for " + arg);
            }
            return argv[++i];
        };
        auto integer = [&](std::uint64_t minimum, std::uint64_t maximum) {
            return parseUnsigned(value(), arg, minimum, maximum);
        };
        constexpr std::uint64_t anyValue = std::numeric_limits<std::uint64_t>::max();

        if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else if (arg == "--width" || arg == "--w") {
            args.board.width = parseDouble(value(), arg);
        } else if (arg == "--height" || arg == "--h") {
            args.board.height = parseDouble(value(), arg);
        } else if (arg == "--radius" || arg == "--r") {
            args.board.minDistance = parseDouble(value(), arg);
        } else if (arg == "--attempts" || arg == "--k") {
            args.board.attempts = static_cast<int>(integer(1, 100000));
        } else if (arg == "--max-score" || arg == "--n") {
            args.board.maxScore = static_cast<int>(integer(1, 1000000));
        } else if ((arg == "--seed" || arg == "--s") && !boards) {
            args.board.seed = integer(0, anyValue);
        } else if (arg == "--trials") {
            args.run.trials = integer(1, 1000000000000ULL);
        } else if (arg == "--mc-seed") {
            args.run.seed = integer(0, anyValue);
        } else if (arg == "--threads") {
            args.run.threads = static_cast<unsigned>(integer(0, mc::kMaxThreads));
        } else if (arg == "--chunk") {
            args.run.chunkSize = integer(1, 1000000000ULL);
        } else if (arg == "--a" && !moves) {
            args.a = value();
        } else if (arg == "--b" && !moves) {
            args.b = value();
        } else if (arg == "--swap-seats" && !moves) {
            args.swapSeats = true;
        } else if (arg == "--target-ci" && match) {
            args.targetCi = parseDouble(value(), arg);
            if (!(args.targetCi > 0.0 && args.targetCi < 0.5)) {
                throw std::runtime_error("--target-ci must lie in (0, 0.5)");
            }
        } else if (arg == "--rollout" && moves) {
            args.rollout = value();
        } else if (arg == "--top" && moves) {
            args.top = integer(1, anyValue);
        } else if (arg == "--after" && !boards) {
            args.after = integer(0, anyValue);
        } else {
            throw std::runtime_error("unknown option for '" + args.command + "': " + arg);
        }
    }
    return args;
}

// Plays `count` random moves from the opening; reproducible from the seed.
mc::PlayoutState startingPosition(const mc::Topology& topology, const Arguments& args) {
    mc::PlayoutState state(topology);
    const mc::RandomPolicy random;
    mc::Rng rng(mc::streamSeed(args.run.seed, kPositionStream));
    for (std::uint64_t i = 0; i < args.after && !state.isOver(); ++i) {
        state.play(random.choose(state, rng));
    }
    return state;
}

void printBoard(const cells::Board& board) {
    const cells::BoardOptions& o = board.options;
    std::cout << "board     " << o.width << " x " << o.height << "  r=" << o.minDistance
              << " k=" << o.attempts << " n=" << o.maxScore << "  seed=" << o.seed
              << "  cells=" << board.stats.cells << " edges=" << board.stats.edges << "\n";
}

void printPosition(const mc::PlayoutState& state, std::uint64_t requested) {
    const int played = state.topology().edgeCount() - state.openEdgeCount();
    std::cout << "position  after " << played << " moves";
    if (requested > static_cast<std::uint64_t>(played)) {
        std::cout << " (game ended)";
    }
    if (!state.isOver()) {
        std::cout << ", player " << state.currentPlayer() << " to move";
    }
    std::cout << ", score " << state.score(1) << ":" << state.score(2) << ", "
              << state.openEdgeCount() << " open edges\n";
}

void printReport(const mc::RunReport& report, const mc::RunOptions& options, const char* unit) {
    std::cout << "run       " << report.trials << ' ' << unit;
    if (report.stoppedEarly) {
        std::cout << " (target reached, limit " << options.trials << ")";
    }
    std::cout << ", mc-seed " << options.seed << ", " << report.threads << " threads, "
              << std::fixed << std::setprecision(3) << report.seconds << " s\n"
              << std::defaultfloat << std::setprecision(6);
}

void printRate(const char* label, const mc::Proportion& proportion) {
    const mc::Interval interval = proportion.wilson();
    std::cout << "  " << std::left << std::setw(16) << label << std::right << std::fixed
              << std::setprecision(4) << proportion.estimate() << "   [" << interval.low << ", "
              << interval.high << "]\n"
              << std::defaultfloat << std::setprecision(6);
}

void printMargin(const char* label, const mc::RunningStat& stat) {
    std::cout << "  " << std::left << std::setw(16) << label << std::right << std::fixed
              << std::setprecision(3) << "mean " << std::showpos << stat.mean() << std::noshowpos
              << "  +-" << mc::kZ95 * stat.standardError() << "  sd " << stat.stddev()
              << std::setprecision(0) << "  range [" << stat.min() << ", " << stat.max() << "]\n"
              << std::defaultfloat << std::setprecision(6);
}

void printOutcomes(const mc::MatchStats& stats) {
    std::cout << "\nwin probability   estimate  95% interval\n";
    printRate("A wins", stats.aWins);
    printRate("B wins", stats.bWins);
    printRate("player 1 wins", stats.seat1Wins);
    printRate("player 2 wins", stats.seat2Wins);
    std::cout << "  draws           " << stats.draws() << " of " << stats.games() << "\n";
    std::cout << "\nfinal score margin (95% interval of the mean)\n";
    printMargin("A - B", stats.aMargin);
    printMargin("P1 - P2", stats.seat1Margin);
}

void printPolicies(const mc::Policy& a, const mc::Policy& b, bool swapSeats) {
    std::cout << "policies  A=" << a.name() << "  B=" << b.name()
              << (swapSeats ? "  (seats alternate)" : "  (A is player 1)") << "\n";
}

void runMatch(const Arguments& args) {
    const auto a = mc::makePolicy(args.a);
    const auto b = mc::makePolicy(args.b);
    const cells::Board board = cells::buildBoard(args.board);
    const mc::Topology topology(board);
    const mc::PlayoutState start = startingPosition(topology, args);

    const mc::MatchExperiment experiment(start, a, b, args.swapSeats);
    mc::StopRule<mc::MatchStats> stop;
    if (args.targetCi > 0.0) {
        stop = mc::stopWhenWinRateKnown(args.targetCi);
    }
    const auto result = mc::run(experiment, args.run, stop);

    printBoard(board);
    printPosition(start, args.after);
    printPolicies(*a, *b, args.swapSeats);
    printReport(result.report, args.run, "games");
    printOutcomes(result.total);
}

void runMoves(const Arguments& args) {
    const auto rollout = mc::makePolicy(args.rollout);
    const cells::Board board = cells::buildBoard(args.board);
    const mc::Topology topology(board);
    const mc::PlayoutState start = startingPosition(topology, args);

    printBoard(board);
    printPosition(start, args.after);
    if (start.isOver()) {
        std::cout << "the game is over: nothing to evaluate\n";
        return;
    }
    const mc::MoveRanking ranking = mc::rankMoves(start, rollout, args.run);
    std::cout << "rollouts  " << rollout->name() << "\n";
    printReport(ranking.report, args.run, "rollouts per edge");

    std::cout << "\nvalue for player " << start.currentPlayer()
              << " (edge ids match cells_cli on the same board)\n"
              << "  rank   edge   mean margin   95% +-   win rate\n";
    const std::size_t shown = static_cast<std::size_t>(
        std::min<std::uint64_t>(args.top, ranking.moves.size()));
    for (std::size_t i = 0; i < shown; ++i) {
        const mc::MoveEstimate& move = ranking.moves[i];
        std::cout << "  " << std::setw(4) << i + 1 << std::setw(7) << move.edgeId << std::fixed
                  << std::setprecision(3) << std::setw(14) << std::showpos
                  << move.stats.margin.mean() << std::noshowpos << std::setw(9)
                  << mc::kZ95 * move.stats.margin.standardError() << std::setw(11)
                  << std::setprecision(4) << move.stats.wins.estimate() << "\n"
                  << std::defaultfloat << std::setprecision(6);
    }
}

void printQuantity(const char* label, const mc::RunningStat& stat, int precision) {
    std::cout << "  " << std::left << std::setw(24) << label << std::right << std::fixed
              << std::setprecision(precision) << std::setw(10) << stat.mean() << std::setw(10)
              << stat.stddev() << std::setw(10) << stat.min() << std::setw(10) << stat.max()
              << "\n"
              << std::defaultfloat << std::setprecision(6);
}

void runBoards(const Arguments& args) {
    const auto a = mc::makePolicy(args.a);
    const auto b = mc::makePolicy(args.b);
    const mc::BoardEnsembleExperiment experiment(args.board, a, b, args.swapSeats);
    const auto result = mc::run(experiment, args.run);
    const mc::BoardEnsembleStats& stats = result.total;

    const cells::BoardOptions& o = args.board;
    std::cout << "ensemble  " << o.width << " x " << o.height << "  r=" << o.minDistance
              << " k=" << o.attempts << " n=" << o.maxScore << "\n";
    printPolicies(*a, *b, args.swapSeats);
    printReport(result.report, args.run, "boards");

    std::cout << "\nper board                      mean        sd       min       max\n";
    printQuantity("cells", stats.cells, 2);
    printQuantity("playable edges", stats.edges, 2);
    printQuantity("collapsed edges", stats.collapsedEdges, 2);
    printQuantity("removed triangle share", stats.removedTriangleShare, 4);
    printQuantity("total score", stats.totalScore, 2);
    printOutcomes(stats.match);
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Arguments args = parseArguments(argc, argv);
        if (args.command == "match") {
            runMatch(args);
        } else if (args.command == "moves") {
            runMoves(args);
        } else {
            runBoards(args);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "cells_sim: " << error.what() << "\n";
        return 1;
    }
}
