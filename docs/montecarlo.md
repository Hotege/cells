# Monte Carlo simulation architecture

On top of the existing core library sits a separate simulation layer, `cells_mc`, used for batch matches, move evaluation, random-board statistics and the computer opponent. The core library does not depend on it, and the whole layer can be turned off with `-DCELLS_BUILD_MONTECARLO=OFF` (neither front end then has a computer opponent).

## Layers

```text
apps/cells_sim.cpp            Command-line front end: matches, move evaluation, board statistics, best-move search
apps/cells_cli.cpp            Terminal front end ──┐
apps/cells_win32.cpp          GUI → opponent.hpp ──┴→ computer_player.hpp
        │
search.hpp / .cpp             Search layer: choose a move within a time or count budget
experiments.hpp / .cpp        Experiment layer: match win rates · move evaluation · random board sets
        │
        ├── engine.hpp        Parallel engine: chunked scheduling, in-order merging, early stopping (game-agnostic)
        ├── policy.hpp/.cpp   Policy layer: random · greedy · flat Monte Carlo · search
        ├── playout.hpp/.cpp  State layer: read-only Topology + lightweight, copyable PlayoutState
        ├── statistics.hpp    Mergeable estimators: mean/variance, proportion (Wilson interval)
        └── random.hpp        Portable random numbers: SplitMix64 + xoshiro256**
        │
cells_core                    The original core library (used only through include/cells/core.hpp)
```

The headers are in `include/cells/mc/`, the implementation is in `src/mc/`, and the namespace is `cells::mc`.

## Reproducibility

With the same master seed, trial count and chunk size, **the number of threads does not affect the results** (floating-point results are bit-for-bit identical), and this also holds with early stopping:

1. Trial `i` always uses the `i`-th random substream derived from the master seed, regardless of which thread runs it;
2. trials are split into chunks of fixed size, each with its own accumulator;
3. chunk results are merged **strictly in chunk order**, and the stopping rule is also evaluated only after merging, in order;
4. fast threads run at most `4 × thread count` chunks ahead of the earliest unfinished chunk, which bounds the memory used for buffering.

Time-limited searches are the exception: their results depend on the speed of the machine.

The random numbers of the simulation layer do not use implementation-defined standard library distributions. Board generation (`buildBoard`), however, uses `std::uniform_real_distribution` and the like, so **with different standard libraries** (libstdc++ / libc++ / MSVC) the same board seed may produce different boards.

## State layer

`cells::Game` holds the complete `Board` (sites, triangles, polygons), which suits interactive play but not rebuilding for every trial. The simulation layer uses this instead:

- `Topology`: which two cells each edge separates, which edges each cell has, and how many points it is worth. It is read-only after construction and shared by all threads. A "dead cell" with no playable edge (enclosed from the start, score 0, see `Cell::dead()`) belongs to no edge and is never touched during a game, so search and simulation need no special handling; `totalScore` is therefore all the points that can be won in the game.
- `PlayoutState`: the number of edges left per cell, the set of open edges, the scores and the player to move. It can be constructed from the start position or imported from a `cells::Game` in progress. A `Topology` must outlive the states that refer to it.
- The state also maintains two subsets incrementally: **capturing edges** (playing one now closes a cell) and **safe edges** (they close nothing and leave no cell one edge short). Each cell crosses each of these two thresholds only once per game, so `greedy` does not have to scan the whole board on every move; it scans only when the safe edges have run out and it has to choose what to give away.
- A policy that does not need these two subsets should return `false` from `usesEdgeSets()`, which turns the maintenance off during simulation. The default is `true`.

**The rules are implemented a second time here.** When you change the rules in `src/game.cpp`, you must change `src/mc/playout.cpp` to match; `testPlayoutMatchesGame` runs the two implementations side by side move by move and fails if the rules disagree.

## Policies

| Name | Description |
| --- | --- |
| `random` | Picks uniformly at random among the open edges. The baseline, and also the cheapest rollout |
| `greedy` | Closes a cell whenever possible (taking the most points); otherwise plays a safe edge; otherwise gives away the fewest immediate points |
| `mc:N` | Flat Monte Carlo: simulates N games with the random policy for every open edge and picks the one with the largest mean score margin |
| `mc-greedy:N` | Same as above, but both sides use `greedy` in the simulations |
| `search:N` | The search described in the next section, with N `greedy` rollouts in total per move |

Policy objects are shared between threads, so they must be read-only, and their only source of randomness is the `Rng` passed in.

## Search (the computer opponent's interface)

`searchMove` allocates simulations by **sequential halving**: in each round every surviving edge gets the same number of rollouts, then the worse half is eliminated, concentrating the remaining budget on the promising moves. Within one repetition, all candidate edges use the same random stream.

```cpp
#include "cells/mc/search.hpp"

std::atomic<bool> cancel{false};          // another thread sets this to true to abort
cells::mc::SearchOptions options;
options.timeLimit = std::chrono::milliseconds(1000);
options.cancel = &cancel;                 // optional
const cells::mc::SearchResult result = cells::mc::searchMove(game, options);
if (result.edgeId >= 0) {
    game.play(result.edgeId);
}
```

- Set at least one of `timeLimit` and `maxRollouts`. With only `maxRollouts` set, the results are reproducible.
- With only a count set, every candidate edge is simulated at least once per round, so a very small budget will be exceeded.
- The time limit is overrun by at most about half (100 ms for very short limits); cancellation takes effect within a few moves of the simulation in progress. The interrupted repetition is discarded entirely, so all candidate edges always have the same number of samples.
- If not even "one simulation per edge" was completed (an extremely large board, or a very early cancellation), `rollouts == 0` and `edgeId` is the choice of the greedy rule.
- `result.moves` is sorted by "rounds survived first, then mean score margin". Edges further down have fewer samples, so their values are coarser.
- If cancelled before it starts, it returns `edgeId = -1`.
- The call is blocking. A GUI can use the background wrapper in the next section directly.

## Background computer opponent (`apps/opponent.hpp`)

It contains no windowing-system code at all, so it can be tested without a window.

- `BackgroundMover`: chooses a move with a `ComputerPlayer` on a worker thread. The thread touches only its own copy of the `Game`; `cancel()` sets the cancel flag and waits for the thread to finish; the decision is handed over no earlier than `minDuration`. The ready callback runs on the worker thread and may only "post" a notification (Win32 uses `PostMessageW`); it must not wait synchronously for the UI thread.
- `Opponent`: records which sides the computer plays, the level and the thinking time, applies moves, and keeps the edges played in the computer's latest turn. The contract for a UI is simple: call `stop()` before any change to the position not made by the computer, then `resume(game)`; when woken up, call `update(game)`, then `resume(game)`. Stale results that no longer match the position are discarded.

For how the Win32 GUI uses it, see the [README](../README.md#playing-against-the-computer-in-the-gui).

## Command line

A Release build is recommended (single-configuration generators do not optimize by default):

```bash
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

With multi-configuration generators (Visual Studio), use `cmake --build build --config Release` and `ctest --test-dir build -C Release` instead.

### Playing against the computer (`cells_cli`)

```bash
./build/cells_cli --width 400 --height 300 --ai 2 --think 1
```

The computer plays P2. Type `edges` to see the available edges, `play <edge>` to move, and `svg board.svg` to export the current position.

| Command / option | Effect |
| --- | --- |
| `--ai <1\|2>`, `ai <off\|1\|2>` | Which side the computer plays |
| `--level`, `level <random\|greedy\|search>` | Level, default `search` |
| `--think`, `think <seconds>` | Time limit per move when searching, default 1 second |
| `--threads` | Number of search threads, default all |
| `hint` | Suggests a move for the player to move and lists the top 5 candidates |
| `go [n]` | Lets the computer make n moves for the player to move |

Besides the time limit, the search also has a count limit (1000 per open edge), so it does not use up the whole time for nothing in the endgame.

### Simulation and analysis (`cells_sim`)

```bash
# Two policies play on the same board; --swap-seats makes them take turns moving first
./build/cells_sim match --seed 12345 --a search:2000 --b greedy --swap-seats --trials 100

# Stop early once the 95% interval of A's win rate narrows to ±0.01
./build/cells_sim match --a greedy --b greedy --trials 100000 --target-ci 0.01

# Choose a move for a position within a time limit; --moves replays the edges actually played, in order
./build/cells_sim best --seed 12345 --moves 11,351,160 --think 2

# Split the budget evenly over all open edges to evaluate the whole position
./build/cells_sim moves --width 400 --height 300 --seed 7 --after 20 --rollout greedy --trials 4000

# Geometry and win/loss statistics over a large number of random boards
./build/cells_sim boards --a greedy --b greedy --trials 2000
```

The edge numbers printed by `cells_sim` match those of `cells_cli` for the same board parameters. See `cells_sim --help` for all options.

Note that `--seed` (the board seed, as in the other tools) and `--mc-seed` (the simulation seed) are two independent options.

## Extending: adding an experiment

The engine is a header-only template, and any type that satisfies the following contract can be run in parallel:

```cpp
#include "cells/mc/engine.hpp"
#include "cells/mc/statistics.hpp"

// Estimate the probability that a random point in the unit square falls in the quarter circle (π/4).
struct PiExperiment {
    struct Accumulator {
        cells::mc::Proportion inside;
        void merge(const Accumulator& other) { inside.merge(other.inside); }
    };
    struct Workspace {}; // per-thread scratch memory

    Accumulator makeAccumulator() const { return {}; }
    Workspace makeWorkspace() const { return {}; }
    void trial(std::uint64_t /*index*/, cells::mc::Rng& rng, Workspace&, Accumulator& out) const {
        const double x = rng.uniform();
        const double y = rng.uniform();
        out.inside.add(x * x + y * y < 1.0);
    }
};

cells::mc::RunOptions options;
options.trials = 1000000;
const auto result = cells::mc::run(PiExperiment{}, options);
// 4.0 * result.total.inside.estimate()
```

The third argument of `run` is an optional stopping rule, `bool(const Accumulator&, std::uint64_t trials)`, which can also serve as a progress callback. Exceptions thrown inside a trial are rethrown on the calling thread.

Adding a policy: derive from `cells::mc::Policy` and implement `name()` and `choose()`; to use it from the command line, also register it in `makePolicy`.

## Tests

`tests/test_mc.cpp` covers:

- random number reference values, uniformity of bounded integers, merging of estimators;
- in-order merging in the engine, bit-for-bit identical results across threads, early stopping, exception propagation;
- move-by-move comparison of `PlayoutState` with `cells::Game`, and agreement of the incrementally maintained edge sets with a classification from scratch;
- on small boards with 9–13 edges, the **exact solution** of random play is computed by dynamic programming, and the estimates of win rate, mean score margin and the value of every edge must all fall within 5 standard errors;
- the greedy policy chooses uniformly within the best category only;
- search: consistency across threads when limited by count, time limits, cancellation from another thread, legality of moves over a whole game, beating `greedy`;
- interruption part-way on large boards: time limits and cancellation take effect promptly, sample counts stay equal, and it falls back to greedy when there is no time to simulate;
- consistency of experiment results across threads.

`tests/test_opponent.cpp` covers delivery, cancellation and the minimum interval of the background thread, whole games of the computer against itself and against the user, the turn record, and the discarding of stale results.

`cells_win32.exe --selftest` additionally runs through the GUI's play-against-the-computer logic without creating a window.

## Measurements for reference

Environment: a 2-core Linux cloud virtual machine, GCC 13, Release. The numbers are only meant to give a sense of scale.

### Speed

| Scenario | Result |
| --- | --- |
| 1000×700 board with seed 12345 (512 edges), random vs random, 100,000 games, 2 threads | About 0.34 s |
| 1000×700 board with the default seed (521 edges), greedy vs greedy, 100,000 games | 3.7 s on 1 thread, about 2 s on 2 threads (47.8 s / 24.6 s before incremental maintenance) |
| Opening position of the seed 12345 board, `best --think 1` | About 46,000–53,000 rollouts |

Maintaining the edge sets incrementally made `greedy` more than an order of magnitude faster, at the cost of pure random simulation being about 15–25% slower than before.

Time limits and cancellation (1000×700, seed 12345, varying the radius; 1-second limit, 2 threads):

| Open edges | Time for search to return | Rollouts completed | Return after cancel |
| --- | --- | --- | --- |
| 512 | 1.0 s | About 40,000–50,000 | 0.3 ms |
| 2065 | 1.1 s | About 3600–3900 | 0.3 ms |
| 5373 | 1.5 s | 0 (falls back to greedy) | 0.5 ms |
| 24904 | 1.5 s | 0 (falls back to greedy) | 2.8 ms |
| 136214 | 1.5 s | 0 (falls back to greedy) | 24 ms |

### Playing strength (all program against program, alternating who moves first unless noted)

| Scenario | Win rate of the first-named (95% interval) |
| --- | --- |
| 90 edges, 500 per move: `search` vs even allocation, 200 games | 66.5% (60–73%) |
| 90 edges, 2000 per move: `search` vs even allocation, 200 games | 57% (50–64%) |
| 185 edges, 5000 per move: `search` vs even allocation, 60 games | 90% (80–95%) |
| 185 edges, `search:5000` vs `greedy`, 60 games | 60 wins |
| 90 edges, `mc:64` vs `greedy`, 400 games | 0 wins |
| 90 edges, `mc-greedy:64` vs `greedy`, 400 games | 399 wins, about 82 s |
| 512-edge board with seed 12345, computer opponent (0.2 s per move) vs `greedy`, 4 games | 4 wins |
| 2000 random boards with default parameters, `greedy` vs `greedy`, fixed seats | Player 1 win rate 51.9% (49.7–54.0%) |

"Even allocation" means flat Monte Carlo with the same total count per move as `search`, but split evenly over all open edges; it was measured with a temporary program that is not in the repository.

## Caveats when reading the results

- **None of the strength figures above says anything about the level against humans.** The opponents are programs, and against `greedy` the rollout model happens to be the opponent itself.
- Random rollouts assume the opponent often passes up cells it could close, so they underestimate the cost of giving points away.
- In the opening of a large board the differences in value between edges are tiny, and a ranking obtained in a second or two is essentially noise; look at the `95% +-` column.
- If the search budget (the N in `search:N`, or the count that fits within the time limit) is only a few times the number of open edges or even less, each edge gets only a handful of samples and the choice is basically unreliable.
- Picking the maximum out of many noisy estimates systematically inflates the value at the top of the list.
- The 95% intervals are not corrected for multiple comparisons or early stopping.

## Possible future directions

- Search on large boards: evaluate only a subset of candidate edges, or use cheaper rollouts;
- tree search (UCT / MCTS), keeping in mind that the same side moves again after closing a cell;
- endgame chain strategies (deliberately giving up the last few cells to keep control);
- CSV / JSON output.
