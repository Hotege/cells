// Monte Carlo layer: the parallel execution engine.
//
// The engine knows nothing about the game. It runs any type that provides:
//
//   struct Experiment {
//       using Accumulator = ...;  // movable, has merge(const Accumulator&)
//       using Workspace = ...;    // per-thread scratch memory
//
//       Accumulator makeAccumulator() const;   // an empty accumulator
//       Workspace makeWorkspace() const;
//       void trial(std::uint64_t index, Rng& rng,
//                  Workspace& workspace, Accumulator& out) const;
//   };
//
// All three member functions are called concurrently and must not mutate shared
// state.
//
// Reproducibility: trial i always draws from stream i of the master seed, trials
// are grouped into fixed chunks, and chunk results are merged strictly in chunk
// order. The result is therefore bit-for-bit identical for any thread count,
// including when a stop rule ends the run early.
#pragma once

#include "cells/mc/random.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace cells::mc {

struct RunOptions {
    std::uint64_t trials = 10000; // upper bound on the number of trials
    std::uint64_t seed = 1;       // master seed of the simulation
    unsigned threads = 0;         // 0 = one per hardware thread
    std::uint64_t chunkSize = 64; // trials computed and merged as one unit
};

struct RunReport {
    std::uint64_t trials = 0;  // trials contained in the result
    unsigned threads = 0;      // worker threads used
    bool stoppedEarly = false; // the stop rule ended the run
    double seconds = 0.0;      // wall clock time
};

template <class Accumulator>
struct RunResult {
    Accumulator total;
    RunReport report;
};

// Called after each chunk has been merged (in order, never concurrently) with
// the running total and the number of trials it contains. Returning true ends
// the run. It doubles as a progress hook. For reproducible results it must
// depend on its arguments only.
template <class Accumulator>
using StopRule = std::function<bool(const Accumulator&, std::uint64_t)>;

constexpr unsigned kMaxThreads = 1024;

template <class Experiment>
RunResult<typename Experiment::Accumulator> run(
    const Experiment& experiment,
    const RunOptions& options,
    const StopRule<typename Experiment::Accumulator>& stopRule = {}) {
    using Accumulator = typename Experiment::Accumulator;

    if (options.chunkSize == 0) {
        throw std::invalid_argument("monte carlo: chunk size must be at least 1");
    }
    if (options.threads > kMaxThreads) {
        throw std::invalid_argument("monte carlo: too many threads");
    }

    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t chunkCount = options.trials / options.chunkSize +
                                     (options.trials % options.chunkSize != 0 ? 1U : 0U);

    unsigned threads = options.threads;
    if (threads == 0) {
        threads = std::max(1U, std::min(std::thread::hardware_concurrency(), kMaxThreads));
    }
    if (chunkCount < threads) {
        threads = static_cast<unsigned>(std::max<std::uint64_t>(1, chunkCount));
    }

    // Everything below `mutex` is shared between the workers and guarded by it.
    Accumulator total = experiment.makeAccumulator();
    std::mutex mutex;
    std::condition_variable progressed;
    std::map<std::uint64_t, Accumulator> pending; // finished, waiting for their turn
    std::uint64_t nextChunk = 0;
    std::uint64_t mergedChunks = 0;
    std::uint64_t mergedTrials = 0;
    bool halted = false;
    bool stoppedEarly = false;
    std::exception_ptr failure;

    // Bounds how far fast workers may run ahead of the oldest unfinished chunk,
    // which bounds the memory held in `pending`.
    const std::uint64_t window = 4ULL * threads;

    auto chunkLength = [&](std::uint64_t chunk) {
        return std::min(options.chunkSize, options.trials - chunk * options.chunkSize);
    };

    auto halt = [&](std::exception_ptr error) {
        const std::lock_guard<std::mutex> lock(mutex);
        if (error && !failure) {
            failure = error;
        }
        halted = true;
        progressed.notify_all();
    };

    auto worker = [&]() {
        try {
            auto workspace = experiment.makeWorkspace();
            for (;;) {
                std::uint64_t chunk = 0;
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    progressed.wait(lock, [&] {
                        return halted || nextChunk >= chunkCount ||
                               nextChunk < mergedChunks + window;
                    });
                    if (halted || nextChunk >= chunkCount) {
                        return;
                    }
                    chunk = nextChunk++;
                }

                Accumulator partial = experiment.makeAccumulator();
                const std::uint64_t first = chunk * options.chunkSize;
                const std::uint64_t length = chunkLength(chunk);
                for (std::uint64_t offset = 0; offset < length; ++offset) {
                    Rng rng(streamSeed(options.seed, first + offset));
                    experiment.trial(first + offset, rng, workspace, partial);
                }

                const std::lock_guard<std::mutex> lock(mutex);
                if (halted) {
                    return;
                }
                pending.emplace(chunk, std::move(partial));
                while (!halted) {
                    const auto ready = pending.find(mergedChunks);
                    if (ready == pending.end()) {
                        break;
                    }
                    total.merge(ready->second);
                    pending.erase(ready);
                    mergedTrials += chunkLength(mergedChunks);
                    ++mergedChunks;
                    if (stopRule && stopRule(total, mergedTrials) && mergedChunks < chunkCount) {
                        halted = true;
                        stoppedEarly = true;
                    }
                }
                progressed.notify_all();
            }
        } catch (...) {
            halt(std::current_exception());
        }
    };

    if (threads == 1) {
        worker();
    } else {
        std::vector<std::thread> pool;
        pool.reserve(threads);
        try {
            for (unsigned i = 0; i < threads; ++i) {
                pool.emplace_back(worker);
            }
        } catch (...) {
            halt(std::current_exception());
        }
        for (std::thread& thread : pool) {
            thread.join();
        }
    }

    if (failure) {
        std::rethrow_exception(failure);
    }

    RunReport report;
    report.trials = mergedTrials;
    report.threads = threads;
    report.stoppedEarly = stoppedEarly;
    report.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return {std::move(total), report};
}

} // namespace cells::mc
