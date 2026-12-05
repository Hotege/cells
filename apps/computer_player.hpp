// A computer opponent for the front ends, on top of the Monte Carlo layer.
#pragma once

#include "cells/core.hpp"
#include "cells/mc/search.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace cells::app {

class ComputerPlayer {
public:
    enum class Level { Random, Greedy, Search };

    // A search also stops after this many rollouts per open edge, so that small
    // endgame positions do not use up the whole thinking time.
    static constexpr std::uint64_t kRolloutsPerEdge = 1000;

    explicit ComputerPlayer(std::uint64_t seed) : rng_(seed) {}

    Level level = Level::Search;
    double thinkSeconds = 1.0; // search only
    unsigned threads = 0;      // search only, 0 = all
    // Optional: set to true from another thread to end a search early.
    const std::atomic<bool>* cancel = nullptr;

    static Level parseLevel(const std::string& name) {
        if (name == "random") {
            return Level::Random;
        }
        if (name == "greedy") {
            return Level::Greedy;
        }
        if (name == "search") {
            return Level::Search;
        }
        throw std::invalid_argument("level must be random, greedy or search: " + name);
    }

    static const char* levelName(Level level) {
        return level == Level::Random ? "random" : level == Level::Greedy ? "greedy" : "search";
    }
    const char* levelName() const { return levelName(level); }

    // Searches the current position at full strength, whatever the level is.
    mc::SearchResult analyse(const Game& game) {
        mc::SearchOptions options;
        options.timeLimit = std::chrono::milliseconds(std::llround(thinkSeconds * 1000.0));
        options.maxRollouts =
            kRolloutsPerEdge * static_cast<std::uint64_t>(game.remainingEdges());
        options.threads = threads;
        options.seed = rng_();
        options.cancel = cancel;
        return mc::searchMove(game, options);
    }

    // The edge the computer wants to connect; -1 when the game is over.
    int choose(const Game& game) {
        if (game.isOver()) {
            return -1;
        }
        if (level == Level::Search) {
            return analyse(game).edgeId;
        }
        const mc::Topology topology(game.board());
        const mc::PlayoutState position(topology, game);
        if (level == Level::Greedy) {
            return mc::GreedyPolicy().choose(position, rng_);
        }
        return mc::RandomPolicy().choose(position, rng_);
    }

private:
    mc::Rng rng_;
};

} // namespace cells::app
