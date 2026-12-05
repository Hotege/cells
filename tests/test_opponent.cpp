// Headless tests of the computer opponent used by the interactive front ends:
// background thinking, cancellation and turn bookkeeping. Time bounds are
// generous so that slow, instrumented builds pass.

#include "cells/core.hpp"
#include "opponent.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace app = cells::app;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

int gFailures = 0;
int gChecks = 0;

void check(bool condition, const std::string& message) {
    ++gChecks;
    if (!condition) {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

// Stands in for the message queue of a window.
class Bell {
public:
    void ring() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            ++rings_;
        }
        rang_.notify_all();
    }
    // Waits until the bell has rung `count` times in total.
    bool waitFor(int count, std::chrono::milliseconds limit = 30s) {
        std::unique_lock<std::mutex> lock(mutex_);
        return rang_.wait_for(lock, limit, [&] { return rings_ >= count; });
    }
    int rings() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return rings_;
    }

private:
    std::mutex mutex_;
    std::condition_variable rang_;
    int rings_ = 0;
};

cells::Board makeBoard(double radius, double width = 400.0, double height = 300.0) {
    cells::BoardOptions options;
    options.width = width;
    options.height = height;
    options.minDistance = radius;
    options.seed = 7;
    return cells::buildBoard(options);
}

app::ComputerPlayer player(app::ComputerPlayer::Level level, double thinkSeconds = 1.0) {
    app::ComputerPlayer result(1);
    result.level = level;
    result.thinkSeconds = thinkSeconds;
    return result;
}

void testBackgroundMover() {
    using Level = app::ComputerPlayer::Level;
    const cells::Game game(makeBoard(48.0));
    Bell bell;
    app::BackgroundMover mover([&bell] { bell.ring(); });
    check(!mover.busy() && !mover.take(), "A new mover is idle");

    mover.start(game, player(Level::Greedy));
    check(mover.busy(), "Busy after the start");
    check(bell.waitFor(1), "The owner is woken");
    const auto decision = mover.take();
    check(decision && decision->error.empty() && !game.edgeConnected(decision->edgeId) &&
              game.board().edge(decision->edgeId) != nullptr,
          "A decision names an open edge");
    check(!mover.busy() && !mover.take(), "A decision is handed out once");

    auto start = Clock::now();
    mover.start(game, player(Level::Random), 200ms);
    check(!mover.take(), "No decision before the minimum duration");
    check(bell.waitFor(2) && Clock::now() - start >= 200ms, "The minimum duration is kept");
    check(mover.take().has_value(), "The held back decision arrives");

    start = Clock::now();
    mover.start(game, player(Level::Random), 60s);
    mover.cancel();
    check(Clock::now() - start < 10s && !mover.busy() && !mover.take(),
          "Cancelling ends the minimum duration early");

    mover.start(game, player(Level::Search, 3600.0));
    check(!mover.take(), "A long search is not ready at once");
    start = Clock::now();
    mover.cancel();
    check(Clock::now() - start < 10s && !mover.busy(), "A long search is cancelled promptly");
    check(bell.rings() == 2, "Cancelled work never wakes the owner");

    mover.start(game, player(Level::Search, 3600.0));
    mover.start(game, player(Level::Search, 0.05));
    check(bell.waitFor(3), "A new start replaces the work in progress");
    const auto searched = mover.take();
    check(searched && searched->search.rollouts > 0 && searched->edgeId >= 0 &&
              searched->search.moves.front().edgeId == searched->edgeId,
          "A search decision carries its statistics");

    // Left running on purpose: the destructor has to stop it.
    mover.start(game, player(Level::Search, 3600.0));
}

void testLargeBoardCancel() {
    const cells::Game game(makeBoard(10.0, 1000.0, 700.0));
    app::BackgroundMover mover;
    mover.start(game, player(app::ComputerPlayer::Level::Search, 3600.0));
    std::this_thread::sleep_for(300ms);
    const auto start = Clock::now();
    mover.cancel();
    check(Clock::now() - start < 5s, "Cancelling is quick on a large board, too");
}

// Lets the computer play until it is the user's turn or the game is over.
// Returns the reports of the moves made.
std::vector<app::Opponent::Report> playComputer(app::Opponent& opponent,
                                                cells::Game& game,
                                                Bell& bell) {
    std::vector<app::Opponent::Report> reports;
    while (opponent.toMove(game)) {
        const int expected = bell.rings() + 1;
        opponent.resume(game);
        if (!bell.waitFor(expected)) {
            break;
        }
        const auto report = opponent.update(game);
        if (!report || !report->error.empty()) {
            break;
        }
        reports.push_back(*report);
    }
    return reports;
}

app::Opponent::Settings seats(bool one, bool two, app::ComputerPlayer::Level level) {
    app::Opponent::Settings settings;
    settings.seat1 = one;
    settings.seat2 = two;
    settings.level = level;
    settings.thinkSeconds = 0.02;
    settings.minMoveTime = 0ms;
    return settings;
}

void testOpponentAgainstItself() {
    using Level = app::ComputerPlayer::Level;
    for (Level level : {Level::Random, Level::Greedy, Level::Search}) {
        const cells::Board board = makeBoard(60.0);
        cells::Game game(board);
        Bell bell;
        app::Opponent opponent(3, [&bell] { bell.ring(); });
        opponent.resume(game);
        check(!opponent.thinking() && !opponent.toMove(game), "Without a seat nothing happens");
        opponent.configure(seats(true, true, level));
        const auto reports = playComputer(opponent, game, bell);
        check(game.isOver() && reports.size() == board.edges.size(),
              "Two computer seats finish a game");

        int total = 0;
        for (const cells::Cell& cell : board.cells) {
            total += cell.score;
        }
        check(game.score(1) + game.score(2) == total, "All cells are scored");

        // Replay the reports to verify the bookkeeping of turns.
        bool consistent = true;
        int edges = 0;
        int points = 0;
        for (const app::Opponent::Report& report : reports) {
            ++edges;
            points += report.move.pointsGained;
            consistent = consistent && report.turnEdges == edges && report.turnPoints == points;
            if (!report.move.extraTurn) {
                edges = 0;
                points = 0;
            }
        }
        check(consistent, "Turn totals follow the extra turns");
        check(!reports.empty() &&
                  app::describeMove(reports.back(), game).find("Final result") != std::string::npos,
              "The last description announces the result");
    }
}

void testOpponentWithUser() {
    const cells::Board board = makeBoard(60.0);
    cells::Game game(board);
    Bell bell;
    app::Opponent opponent(5, [&bell] { bell.ring(); });
    opponent.configure(seats(false, true, app::ComputerPlayer::Level::Greedy));
    check(!opponent.toMove(game), "The user starts");

    bool alternates = true;
    bool highlighted = true;
    while (!game.isOver()) {
        if (!opponent.toMove(game)) {
            alternates = alternates && game.currentPlayer() == 1;
            opponent.forgetTurn();
            game.play(game.availableEdges().front());
            highlighted = highlighted && opponent.recentEdges().empty();
            continue;
        }
        const auto reports = playComputer(opponent, game, bell);
        if (reports.empty()) {
            break;
        }
        // One whole turn: exactly its edges are remembered.
        std::vector<int> made;
        for (const app::Opponent::Report& report : reports) {
            made.push_back(report.move.edgeId);
            alternates = alternates && report.move.player == 2;
        }
        highlighted = highlighted && made == opponent.recentEdges();
    }
    check(game.isOver() && alternates, "User and computer keep to their seats");
    check(highlighted, "The computer's latest turn is remembered edge by edge");
}

void testOpponentInterrupted() {
    cells::Game game(makeBoard(48.0));
    Bell bell;
    app::Opponent opponent(9, [&bell] { bell.ring(); });
    app::Opponent::Settings slow = seats(true, false, app::ComputerPlayer::Level::Search);
    slow.thinkSeconds = 3600.0;
    opponent.configure(slow);
    opponent.resume(game);
    check(opponent.thinking() && !opponent.update(game), "No move while still thinking");
    opponent.stop();
    check(!opponent.thinking() && !opponent.update(game) && bell.rings() == 0 &&
              game.remainingEdges() == static_cast<int>(game.board().edges.size()),
          "A stopped computer leaves the game alone");

    // A decision that arrives for a position which has changed meanwhile.
    opponent.configure(seats(true, true, app::ComputerPlayer::Level::Greedy));
    opponent.resume(game);
    check(bell.waitFor(1), "Decided");
    game.play(game.availableEdges().front());
    const int remaining = game.remainingEdges();
    check(!opponent.update(game) && game.remainingEdges() == remaining && !opponent.thinking(),
          "A stale decision is dropped");
    opponent.resume(game);
    check(bell.waitFor(2) && opponent.update(game).has_value(), "and the computer thinks again");

    // New settings abandon the old work.
    opponent.configure(slow);
    opponent.resume(game);
    opponent.configure(seats(false, false, app::ComputerPlayer::Level::Greedy));
    opponent.resume(game);
    check(!opponent.thinking() && !opponent.toMove(game), "Giving up the seats stops the thinking");
}

} // namespace

int main() {
    try {
        testBackgroundMover();
        testLargeBoardCancel();
        testOpponentAgainstItself();
        testOpponentWithUser();
        testOpponentInterrupted();
    } catch (const std::exception& error) {
        ++gFailures;
        std::cerr << "UNCAUGHT EXCEPTION: " << error.what() << '\n';
    }
    std::cout << gChecks << " checks, " << gFailures << " failures\n";
    return gFailures == 0 ? 0 : 1;
}
