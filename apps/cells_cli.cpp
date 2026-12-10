#include "cells/core.hpp"
#include "svg_export.hpp"
#ifdef CELLS_HAS_MONTECARLO
#include "computer_player.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Arguments {
    cells::BoardOptions options;
    bool autoPlay = false;
    int autoMoves = 0;
    std::string svgPath;
#ifdef CELLS_HAS_MONTECARLO
    int computerSeat = 0; // 1 or 2, 0 = two human players
    std::string level = "search";
    double thinkSeconds = 1.0;
    unsigned threads = 0;
#endif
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
        << "Usage: cells_cli [options]\n"
        << "  --width <w>        rectangle width (default 1000)\n"
        << "  --height <h>       rectangle height (default 700)\n"
        << "  --radius <r>       Poisson inhibition radius (default 48)\n"
        << "  --attempts <k>     candidates per active point (default 30)\n"
        << "  --max-score <n>    scores are uniform in [1,n] (default 9)\n"
        << "  --seed <integer>   board seed\n"
        << "  --auto [count]     auto-play count moves (default all)\n"
        << "  --svg <file>       write an SVG snapshot and continue\n"
#ifdef CELLS_HAS_MONTECARLO
        << "  --ai <1|2>         let the computer play this seat\n"
        << "  --level <name>     random, greedy or search (default search)\n"
        << "  --think <seconds>  time per searched move (default 1)\n"
        << "  --threads <count>  search threads, 0 = all (default 0)\n"
#endif
        << "  --help             show this message\n";
}

#ifdef CELLS_HAS_MONTECARLO
double parseThinkSeconds(const std::string& text) {
    const double seconds = parseDouble(text, "think time");
    if (!(seconds >= 0.001 && seconds <= 3600.0)) {
        throw std::runtime_error("think time must lie in [0.001, 3600] seconds");
    }
    return seconds;
}
#endif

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
        } else if (arg == "--auto") {
            args.autoPlay = true;
            args.autoMoves = std::numeric_limits<int>::max();
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                args.autoMoves = static_cast<int>(parseUnsigned(argv[++i], arg));
            }
        } else if (arg == "--svg") {
            args.svgPath = value(arg);
#ifdef CELLS_HAS_MONTECARLO
        } else if (arg == "--ai") {
            const std::uint64_t seat = parseUnsigned(value(arg), arg);
            if (seat != 1 && seat != 2) {
                throw std::runtime_error("--ai expects 1 or 2");
            }
            args.computerSeat = static_cast<int>(seat);
        } else if (arg == "--level") {
            args.level = value(arg);
            cells::app::ComputerPlayer::parseLevel(args.level);
        } else if (arg == "--think") {
            args.thinkSeconds = parseThinkSeconds(value(arg));
        } else if (arg == "--threads") {
            const std::uint64_t threads = parseUnsigned(value(arg), arg);
            if (threads > cells::mc::kMaxThreads) {
                throw std::runtime_error("--threads is too large");
            }
            args.threads = static_cast<unsigned>(threads);
#endif
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            throw std::runtime_error("unknown option: " + arg);
        }
    }
    return args;
}

void printHelp() {
    std::cout
        << "\nCommands:\n"
        << "  play <edge>       connect an edge (alias: p)\n"
        << "  edges [open|all]  list edges; default lists open edges\n"
        << "  cells [id]        list cell details\n"
        << "  auto [count]      play random moves (default: one)\n"
        << "  svg [file]        write an SVG snapshot\n"
        << "  new [seed]        start a new board\n"
#ifdef CELLS_HAS_MONTECARLO
        << "  ai <off|1|2>      choose the seat the computer plays\n"
        << "  level <name>      computer strength: random, greedy or search\n"
        << "  think <seconds>   time per searched move\n"
        << "  hint              search the current position and suggest edges\n"
        << "  go [count]        let the computer make the next move(s)\n"
#endif
        << "  help              show this help\n"
        << "  quit              exit\n";
}

void printState(const cells::Game& game) {
    const cells::Board& board = game.board();
    std::cout << "\n";
    std::cout << "board " << board.options.width << " x " << board.options.height
              << "  r=" << board.options.minDistance << " k=" << board.options.attempts
              << " n=" << board.options.maxScore << "  seed=" << board.options.seed << "\n";
    std::cout << "sites=" << board.stats.points << " cells=" << board.stats.cells
              << " edges=" << board.stats.edges << " triangles=" << board.stats.triangles
              << " (removed " << board.stats.removedTriangles << ")"
              << " collapsed slivers=" << board.stats.collapsedEdges << "\n";
    std::cout << "score  P1 " << game.score(1) << "  :  " << game.score(2) << " P2"
              << "   total " << board.totalScore()
              << "   closed " << game.closedCellCount() << "/" << board.stats.cells
              << "   remaining edges " << game.remainingEdges() << "\n";
    if (game.isOver()) {
        if (game.winner() == 0) {
            std::cout << "game over: draw\n";
        } else {
            std::cout << "game over: player " << game.winner() << " wins\n";
        }
    } else {
        std::cout << "turn: player " << game.currentPlayer() << "\n";
    }
}

void printEdges(const cells::Game& game, bool all) {
    const cells::Board& board = game.board();
    int shown = 0;
    for (const cells::Edge& edge : board.edges) {
        const bool open = !game.edgeConnected(edge.id);
        if (!all && !open) {
            continue;
        }
        ++shown;
        std::cout << "  e" << edge.id << "  cells " << edge.cellA << " / " << edge.cellB
                  << "  length " << cells::distance(edge.a, edge.b);
        if (!open) {
            std::cout << "  connected";
        }
        std::cout << "\n";
    }
    if (shown == 0) {
        std::cout << "  (no matching edges)\n";
    }
}

void printCells(const cells::Game& game, int onlyCell) {
    const cells::Board& board = game.board();
    for (const cells::Cell& cell : board.cells) {
        if (onlyCell >= 0 && cell.id != onlyCell) {
            continue;
        }
        std::cout << "  cell " << cell.id << "  score " << cell.score << "  edges "
                  << cell.edgeIds.size() << "  walls " << cell.borderEdgeCount;
        if (cell.dead()) {
            std::cout << "  DEAD (closed from the start, nobody can claim it)";
        } else if (game.cellClosed(cell.id)) {
            std::cout << "  CLOSED by P" << game.cellOwner(cell.id);
        } else {
            std::cout << "  open";
        }
        std::cout << "  polygon " << cell.polygon.size() << " vertices\n";
    }
}

// Reports a move that was just applied to the game.
void printMove(const cells::Game& game, int edgeId, const cells::MoveResult& result,
               const char* who) {
    std::cout << who << "P" << result.player << " connected edge " << edgeId;
    if (!result.closedCells.empty()) {
        std::cout << " and closed";
        for (int cellId : result.closedCells) {
            std::cout << " cell " << cellId << " (+"
                      << game.board().cells[static_cast<std::size_t>(cellId)].score << ")";
        }
        std::cout << "; extra turn";
    }
    std::cout << "\n";
    if (result.gameOver) {
        std::cout << "game over\n";
    }
}

#ifdef CELLS_HAS_MONTECARLO
bool computerMove(cells::Game& game, cells::app::ComputerPlayer& computer) {
    const int edgeId = computer.choose(game);
    if (edgeId < 0) {
        return false;
    }
    const cells::MoveResult result = game.play(edgeId);
    printMove(game, edgeId, result, "computer: ");
    std::cout << std::flush;
    return result.status == cells::MoveStatus::Ok;
}

// Plays as long as it is the computer's turn. Returns true if it moved.
bool computerTurns(cells::Game& game, cells::app::ComputerPlayer& computer, int seat) {
    bool moved = false;
    while (!game.isOver() && game.currentPlayer() == seat && computerMove(game, computer)) {
        moved = true;
    }
    return moved;
}

void printHint(const cells::Game& game, cells::app::ComputerPlayer& computer) {
    if (game.isOver()) {
        std::cout << "the game is already over\n";
        return;
    }
    const cells::mc::SearchResult result = computer.analyse(game);
    const std::ios::fmtflags flags = std::cout.flags();
    const std::streamsize precision = std::cout.precision();
    std::cout << std::fixed << std::setprecision(2) << "suggestion for P" << game.currentPlayer()
              << ": edge " << result.edgeId << "  (" << result.rollouts << " rollouts, "
              << result.seconds << " s)\n";
    const std::size_t shown = std::min<std::size_t>(5, result.moves.size());
    for (std::size_t i = 0; i < shown; ++i) {
        const cells::mc::MoveEstimate& move = result.moves[i];
        std::cout << "  e" << move.edgeId;
        if (move.stats.margin.count() > 0) {
            std::cout << "  expected final margin " << move.stats.margin.mean() << " +-"
                      << cells::mc::kZ95 * move.stats.margin.standardError();
        } else {
            std::cout << "  only open edge";
        }
        std::cout << "\n";
    }
    std::cout.flags(flags);
    std::cout.precision(precision);
}
#endif

std::uint64_t timeSeed() {
    return static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
}

} // namespace

int main(int argc, char** argv) {
    try {
        Arguments args = parseArguments(argc, argv);
        std::unique_ptr<cells::Game> game;
        std::mt19937_64 random(timeSeed());

#ifdef CELLS_HAS_MONTECARLO
        cells::app::ComputerPlayer computer(timeSeed());
        computer.level = cells::app::ComputerPlayer::parseLevel(args.level);
        computer.thinkSeconds = args.thinkSeconds;
        computer.threads = args.threads;
        int computerSeat = args.computerSeat;
#endif
        // Hands over to the computer when it is its turn.
        auto respond = [&]() {
#ifdef CELLS_HAS_MONTECARLO
            return computerTurns(*game, computer, computerSeat);
#else
            return false;
#endif
        };

        auto rebuild = [&](std::uint64_t seed) {
            cells::BoardOptions options = args.options;
            options.seed = seed;
            game = std::make_unique<cells::Game>(cells::buildBoard(options));
            std::cout << "Generated board (seed " << seed << ")\n";
        };

        rebuild(args.options.seed);
        printState(*game);
        printHelp();

        if (args.autoMoves > 0) {
            int moves = 0;
            while (moves < args.autoMoves && !game->isOver()) {
                const std::vector<int> available = game->availableEdges();
                if (available.empty()) {
                    break;
                }
                const int edgeId = available[static_cast<std::size_t>(random() % available.size())];
                game->play(edgeId);
                ++moves;
            }
            std::cout << "\nauto-played " << moves << " moves\n";
            printState(*game);
        }

        if (!args.svgPath.empty()) {
            std::ofstream file(args.svgPath, std::ios::binary);
            if (!file) {
                throw std::runtime_error("cannot open output file: " + args.svgPath);
            }
            file << cells::svg::render(*game, "Terminal UI snapshot");
            std::cout << "wrote " << args.svgPath << "\n";
        }

        if (args.autoPlay) {
            return 0;
        }

#ifdef CELLS_HAS_MONTECARLO
        if (computerSeat != 0) {
            std::cout << "\nthe computer plays P" << computerSeat << " (" << computer.levelName()
                      << ")\n";
        }
#endif
        if (respond()) {
            printState(*game);
        }

        std::string line;
        while (true) {
            std::cout << "\n> " << std::flush;
            if (!std::getline(std::cin, line)) {
                break;
            }
            std::istringstream input(line);
            std::string command;
            input >> command;
            if (command.empty()) {
                continue;
            }
            if (command == "quit" || command == "q" || command == "exit") {
                break;
            }
            if (command == "help" || command == "h" || command == "?") {
                printHelp();
                continue;
            }
            if (command == "play" || command == "p") {
                int edgeId = -1;
                if (!(input >> edgeId)) {
                    std::cout << "usage: play <edge>\n";
                    continue;
                }
                const cells::MoveResult result = game->play(edgeId);
                switch (result.status) {
                case cells::MoveStatus::Ok:
                    printMove(*game, edgeId, result, "");
                    respond();
                    printState(*game);
                    break;
                case cells::MoveStatus::AlreadyConnected:
                    std::cout << "edge " << edgeId << " is already connected\n";
                    break;
                case cells::MoveStatus::InvalidEdge:
                    std::cout << "edge " << edgeId << " does not exist\n";
                    break;
                case cells::MoveStatus::GameOver:
                    std::cout << "the game is already over\n";
                    break;
                }
                continue;
            }
            if (command == "edges" || command == "e") {
                std::string mode;
                input >> mode;
                printEdges(*game, mode == "all");
                continue;
            }
            if (command == "cells" || command == "c") {
                int cellId = -1;
                input >> cellId;
                printCells(*game, cellId);
                continue;
            }
            if (command == "auto" || command == "a") {
                int count = 1;
                if (!(input >> count)) {
                    count = 1;
                }
                int moves = 0;
                while (moves < count && !game->isOver()) {
                    const std::vector<int> available = game->availableEdges();
                    if (available.empty()) {
                        break;
                    }
                    game->play(available[static_cast<std::size_t>(random() % available.size())]);
                    ++moves;
                }
                std::cout << "played " << moves << " random moves\n";
                respond();
                printState(*game);
                continue;
            }
            if (command == "svg") {
                std::string path = "cells.svg";
                input >> path;
                std::ofstream file(path, std::ios::binary);
                if (!file) {
                    std::cout << "cannot open " << path << "\n";
                    continue;
                }
                file << cells::svg::render(*game, "Terminal UI snapshot");
                std::cout << "wrote " << path << "\n";
                continue;
            }
            if (command == "new") {
                std::uint64_t seed = args.options.seed;
                input >> seed;
                if (!input) {
                    seed = timeSeed();
                }
                rebuild(seed);
                respond();
                printState(*game);
                continue;
            }
#ifdef CELLS_HAS_MONTECARLO
            if (command == "hint") {
                printHint(*game, computer);
                continue;
            }
            if (command == "go" || command == "g") {
                int count = 1;
                if (!(input >> count)) {
                    count = 1;
                }
                for (int moves = 0; moves < count && computerMove(*game, computer); ++moves) {
                }
                respond();
                printState(*game);
                continue;
            }
            if (command == "ai") {
                std::string seat;
                input >> seat;
                if (seat != "off" && seat != "1" && seat != "2") {
                    std::cout << "usage: ai <off|1|2>\n";
                    continue;
                }
                computerSeat = seat == "off" ? 0 : seat == "1" ? 1 : 2;
                if (computerSeat == 0) {
                    std::cout << "the computer is off\n";
                } else {
                    std::cout << "the computer plays P" << computerSeat << " ("
                              << computer.levelName() << ")\n";
                }
                if (respond()) {
                    printState(*game);
                }
                continue;
            }
            if (command == "level" || command == "think") {
                std::string text;
                input >> text;
                try {
                    if (command == "level") {
                        computer.level = cells::app::ComputerPlayer::parseLevel(text);
                    } else {
                        computer.thinkSeconds = parseThinkSeconds(text);
                    }
                    std::cout << "level " << computer.levelName() << ", " << computer.thinkSeconds
                              << " s per searched move\n";
                } catch (const std::exception& error) {
                    std::cout << error.what() << "\n";
                }
                continue;
            }
#endif
            std::cout << "unknown command; type help\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "cells_cli: " << error.what() << "\n";
        return 1;
    }
}
