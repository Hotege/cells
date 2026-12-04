#include "cells/core.hpp"
#include "svg_export.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Arguments {
    cells::BoardOptions options;
    int moves = 0;
    std::string output = "cells.svg";
    std::string title = "Headless snapshot";
    std::uint64_t playSeed = 0x5eed5eedULL;
};

std::uint64_t parseUnsigned(const std::string& text, const std::string& option) {
    try {
        std::size_t consumed = 0;
        const unsigned long long value = std::stoull(text, &consumed);
        if (consumed != text.size()) {
            throw std::invalid_argument("trailing characters");
        }
        return static_cast<std::uint64_t>(value);
    } catch (const std::exception&) {
        throw std::runtime_error("invalid value for " + option + ": " + text);
    }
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
        << "Usage: cells_snapshot [options]\n"
        << "  --width <w>        rectangle width (default 1000)\n"
        << "  --height <h>       rectangle height (default 700)\n"
        << "  --radius <r>       Poisson inhibition radius (default 48)\n"
        << "  --attempts <k>     Poisson candidates per active point (default 30)\n"
        << "  --max-score <n>    scores are uniform in [1,n] (default 9)\n"
        << "  --seed <integer>   board seed\n"
        << "  --play-seed <int>  deterministic random-play seed\n"
        << "  --moves <count>    auto-play this many random moves (default 0)\n"
        << "  --output <file>    SVG output path (default cells.svg)\n"
        << "  --title <text>     title shown in the SVG\n"
        << "  --help             show this message\n";
}

Arguments parseArguments(int argc, char** argv) {
    Arguments args;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](const std::string& option) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error("missing value for " + option);
            }
            return argv[++i];
        };
        if (arg == "--width" || arg == "--w") {
            args.options.width = parseDouble(value(arg), arg);
        } else if (arg == "--height" || arg == "--h") {
            args.options.height = parseDouble(value(arg), arg);
        } else if (arg == "--radius" || arg == "--r") {
            args.options.minDistance = parseDouble(value(arg), arg);
        } else if (arg == "--attempts" || arg == "--k") {
            args.options.attempts = static_cast<int>(parseUnsigned(value(arg), arg));
        } else if (arg == "--max-score" || arg == "--n") {
            args.options.maxScore = static_cast<int>(parseUnsigned(value(arg), arg));
        } else if (arg == "--seed" || arg == "--s") {
            args.options.seed = parseUnsigned(value(arg), arg);
        } else if (arg == "--play-seed") {
            args.playSeed = parseUnsigned(value(arg), arg);
        } else if (arg == "--moves") {
            args.moves = static_cast<int>(parseUnsigned(value(arg), arg));
        } else if (arg == "--output") {
            args.output = value(arg);
        } else if (arg == "--title") {
            args.title = value(arg);
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            throw std::runtime_error("unknown option: " + arg);
        }
    }
    return args;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Arguments args = parseArguments(argc, argv);
        cells::Game game(cells::buildBoard(args.options));
        std::mt19937_64 random(args.playSeed);
        int played = 0;
        while (played < args.moves && !game.isOver()) {
            const std::vector<int> available = game.availableEdges();
            if (available.empty()) {
                break;
            }
            const int edgeId = available[static_cast<std::size_t>(random() % available.size())];
            const cells::MoveResult result = game.play(edgeId);
            if (result.status != cells::MoveStatus::Ok) {
                throw std::runtime_error("auto-play produced an invalid move");
            }
            ++played;
        }

        std::ofstream file(args.output, std::ios::binary);
        if (!file) {
            throw std::runtime_error("cannot open output file: " + args.output);
        }
        file << cells::svg::render(game, args.title);
        if (!file) {
            throw std::runtime_error("failed while writing output file: " + args.output);
        }

        const cells::Board& board = game.board();
        std::cout << "Wrote " << args.output << "\n"
                  << "sites=" << board.stats.points
                  << " cells=" << board.stats.cells
                  << " edges=" << board.stats.edges
                  << " collapsed=" << board.stats.collapsedEdges
                  << " triangles=" << board.stats.triangles
                  << " kept=" << board.stats.keptTriangles
                  << " removed=" << board.stats.removedTriangles << "\n"
                  << "moves=" << played
                  << " remaining=" << game.remainingEdges()
                  << " score=" << game.score(1) << ':' << game.score(2)
                  << " closed=" << game.closedCellCount() << '/' << board.stats.cells << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "cells_snapshot: " << error.what() << "\n";
        return 1;
    }
}
