# Cells — a Poisson-disk / Delaunay / Voronoi edge-connecting territory game

A C++17 project that keeps geometry generation completely separate from the game rules:

- **Core library** (`cells_core`): Poisson-disk sampling, Delaunay triangulation based on [CDT](https://github.com/artem-ogre/CDT), circumcenter filtering, a Voronoi diagram bounded by a rectangle, and a two-player game state machine.
- **UI**: independently implemented native Win32 and terminal front ends, plus a windowless SVG snapshot tool. The UI talks to the core library only through `include/cells/core.hpp` (the computer opponent additionally uses the simulation layer).
- **Monte Carlo simulation layer** (`cells_mc`): a reproducible multithreaded simulation engine, move policies, search and experiments. It provides play against the computer in both the GUI and the terminal, plus the command-line tool `cells_sim`. See [docs/montecarlo.md](docs/montecarlo.md).

![Late game](docs/board-late.png)

*Screenshots are produced by the windowless `cells_snapshot` tool: [initial position](docs/board-initial.png) · [late game](docs/board-late.png) · [final position](docs/board-final.png).*

## Layout

```text
include/cells/core.hpp      Public API of the core library
src/poisson.cpp             Bridson Poisson-disk sampling
src/board.cpp               CDT Delaunay + circumcenter filter + clipped Voronoi + random scores
src/game.cpp                Two-player rules: connecting edges, closing cells, extra turns
include/cells/mc/           Public headers of the Monte Carlo layer (engine, statistics, policies, experiments, search)
src/mc/                     Implementation of the Monte Carlo layer
apps/cells_sim.cpp          Command-line tool for Monte Carlo simulation
apps/cells_win32.cpp        Win32 GUI (menu bar, parameter editing, windowless self-test/preview)
apps/cells_cli.cpp          Interactive terminal front end
apps/cells_snapshot.cpp     Windowless SVG snapshot tool
apps/svg_export.hpp         Shared SVG renderer (not part of the core library)
apps/computer_player.hpp    Computer opponent: level and thinking time (shared by both front ends)
apps/opponent.hpp           GUI computer opponent: seats, background thinking, cancellation (no window code)
tests/test_core.cpp         Windowless tests (including narrow-board regression cases)
tests/test_mc.cpp           Simulation layer tests (including checks against exact solutions on small boards)
tests/test_opponent.cpp     Tests for the background computer opponent
docs/montecarlo.md          Architecture notes for the simulation layer
third_party/CDT             Git submodule: upstream CDT at commit 2a67cbd (MPL-2.0)
```

## Building

Requirements: CMake ≥ 3.20 and a C++17 compiler. CDT is a git submodule, so fetch it before building (this step needs network access):

```bash
git submodule update --init
```

Windows (MinGW + Ninja, or Visual Studio):

```powershell
cmake -S . -B build -G Ninja
cmake --build build
```

Linux / macOS (the Win32 UI is not built by default):

```bash
cmake -S . -B build
cmake --build build
```

Targets you do not need can be turned off:

```bash
cmake -S . -B build -DCELLS_BUILD_WIN32_UI=OFF -DCELLS_BUILD_TOOLS=OFF
```

## Running

GUI (Windows):

```powershell
.\build\cells_win32.exe --width 1000 --height 700 --radius 48 --attempts 30 --max-score 9
```

Controls: click an open edge to connect it; `R` / `F5` starts a new game; `C` lets the computer play player 2; `S` exports `cells_ui_snapshot.svg`; `Esc` quits.

## Playing against the computer in the GUI

```powershell
.\build\cells_win32.exe --ai 2 --think 1
```

- **Choosing seats**: click the `human` / `computer` label on a player card on the right, or use the **Computer** menu; `C` toggles the computer playing P2. Give both seats to the computer to watch.
- **Level**: menu Computer → Random moves / Greedy rule / Monte Carlo search (default); for search you can choose a maximum of 0.3 / 1 / 3 / 10 seconds per move.
- The computer thinks on a background thread and the window stays responsive; clicks on the board do nothing during the computer's turn. Changing the board, changing settings or opening the parameter panel aborts the current search immediately (it restarts when the panel is closed).
- Moves are at least about 0.35 seconds apart, so a run of captures can be followed; the edges of the computer's latest turn are shown in purple, and the status bar gives the number of edges and points for that turn.
- `est. margin` in the status bar is the search's estimate of the final score difference (computer minus opponent), obtained by simulating greedy play by both sides; treat it as a rough guide only.
- On very large boards (more than a few thousand edges at the default 1 second) there is no time to search, so the computer falls back to the greedy rule and says so in the status bar.

| Option | Effect |
| --- | --- |
| `--ai <1\|2\|both>` | Which side the computer plays |
| `--level <random\|greedy\|search>` | Level |
| `--think <seconds>` | Time limit per move when searching, 0.001–3600 |
| `--threads <t>` | Number of search threads, default 0 (all) |

## Changing parameters in the GUI

The window has a menu bar, and `w`, `h`, `r`, `k` and `n` can all be changed at run time without restarting:

- **Parameters → Edit parameters…** (shortcut `P`): the right-hand panel turns into a parameter editor. `Tab` / `↑` / `↓` move between fields, type digits directly, `Enter` applies, `Esc` cancels; you can also click the fields and the Apply / Cancel buttons. Applying immediately rebuilds the board with the same seed, which makes it easy to compare the effect of different parameters.
- **Parameters → Reset to defaults**: restores the defaults of 1000×700, r=48, k=30, n=9.
- **Game → New board** (`R`): keeps the current parameters and picks a new random seed.
- Input is validated: if a field is malformed, `w`/`h` is outside 100–20000, `r` is outside 2–5000, `k` is outside 1–500, `n` is outside 1–999, or the board is too dense (the sampling grid is too large), the editor stays open and shows the reason in red.

![Parameter panel](docs/ui-settings.png)

Command-line arguments still work, but only as the initial values at startup.

Colors: all connected edges use the same neutral color (it does not show who connected them); cell ownership is shown only by the cell's fill color — light red for player 1, light blue for player 2. The one exception is that the edges of the computer's latest turn are temporarily shown in purple.

Parameters also have short aliases: `--w`, `--h`, `--r`, `--k`, `--n`, `--s`.

Terminal front end:

```powershell
.\build\cells_cli.exe --seed 12345
```

Common commands: `play <edge>`, `edges open`, `cells`, `auto [count]`, `svg out.svg`, `new [seed]`, `quit`.

Playing against the computer: add `--ai 2` to let it play player 2 (`--think <seconds>` sets the thinking time per move, `--level random|greedy|search` picks the level); use `hint` during a game to ask for a suggestion.

Checking the UI logic without a window (no window is created):

```powershell
# The full chain: argument parsing / validation / panel layout / applying parameters, plus a game against the computer
.\build\cells_win32.exe --selftest

# Draw the current UI (including the parameter panel) to a bitmap to check the layout
.\build\cells_win32.exe --seed 12345 --preview ui.bmp --settings
```

Play a whole game automatically without a window and export it as SVG:

```powershell
.\build\cells_snapshot.exe --seed 12345 --moves 10000 --output board.svg
```

## Monte Carlo simulation

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/cells_cli --width 400 --height 300 --ai 2             # play in the terminal (for the GUI see above)
./build/cells_sim match  --a greedy --b random --swap-seats   # win rates between policies
./build/cells_sim best   --seed 12345 --moves 11,351 --think 2 # choose a move for a given position
./build/cells_sim moves  --width 400 --height 300 --after 20  # evaluate every edge in the current position
./build/cells_sim boards --trials 2000                        # statistics over a set of random boards
```

For the same seed, trial count and chunk size, results do not depend on the number of threads. For the layered design, how to extend it and how to read the results, see [docs/montecarlo.md](docs/montecarlo.md). If you do not need it, turn it off with `-DCELLS_BUILD_MONTECARLO=OFF` (for example when the compiler lacks `std::thread` support).

## Android version

`android/` is the phone version: the UI is rewritten in Java, while the board, rules and computer opponent reuse this repository's C++ code through JNI. See [android/README.md](android/README.md) for how to build it, its features and known limitations; run `git submodule update --init` to fetch CDT before building.

## Game rules

1. Each Voronoi cell gets a uniformly random score in `[1, n]` when it is generated. A "dead cell" with no playable edge (see step 5 of the geometry pipeline below) scores 0, is enclosed from the start and belongs to neither player.
2. All playable interior Voronoi edges start out open (not connected).
3. Player 1 moves first, and the players take turns connecting one open edge.
4. After an edge is connected, the two cells next to it are checked. If **every outline edge** of a cell is complete (playable edges are connected; walls and collapsed degenerate edges always count as complete), the cell closes and the current player gets its score. Closure is decided edge by edge along the cell polygon, so it matches exactly the enclosure you see on screen.
5. If at least one cell was closed during the move, the current player moves again; closing several cells at once still grants only one extra move.
6. The rectangle's border is a pre-existing wall, not a playable edge; border cells are enclosed by interior Voronoi edges together with sides of the rectangle.
7. The game ends once every playable edge is connected (at that point every cell is necessarily closed, and all except dead cells have been scored). The higher total wins; equal totals are a draw.

## Geometry pipeline

1. **Poisson-disk sampling**: Bridson's algorithm, accelerated with a grid; any two points are at least `r` apart, and each active point tries `k` candidates.
2. **Delaunay triangulation**: the samples are handed to CDT; calling `eraseSuperTriangle()` yields the Delaunay triangulation of the point set.
3. **Circumcenter filtering**: the circumcenter and circumradius of every triangle are computed, and triangles whose circumcenter lies inside the rectangle are kept. `Board::triangles` also retains the removed triangles along with their `kept` flag, for inspection and visualization.
4. **Bounded Voronoi diagram**: for each site, start from the rectangle and clip it by half-planes using the perpendicular bisectors with its Delaunay neighbors, giving the Voronoi cell clipped to the rectangle.
   - This is equivalent to "connecting the circumcenters of the kept triangles": the circumcenter of a removed triangle lies outside the rectangle, so after clipping it is not a vertex of any bounded cell; the rectangle's border takes the place of the unbounded rays.
   - During clipping, each new edge is tagged directly with its "dual site", and border edges are marked as walls, so shared edges do not need their ownership reconstructed from floating-point coordinates.
   - The interior edge shared by two adjacent cells is normalized into a single `Edge` referenced by both cells.
5. **Edge collapsing (marked as connected from the start)**: for an edge collapsed into a wall, the cells on both sides keep that part of their outline, **and it is drawn in the same style as a connected edge**, but it no longer has to be connected. There are two rules:
   - Three nearly collinear sites produce Voronoi slivers shorter than one pixel. Such an edge can be neither seen nor clicked on screen, yet would still have to be "connected", so the cell would look enclosed but never score. Edges shorter than `minimumPlayableEdgeLength()` (`BoardOptions::minEdgeFraction · r`, default `0.12 · r`) are therefore collapsed into walls.
   - A cell with only one playable edge left can be enclosed in a single move, a free capture for the first player. This mostly happens in corners: the two sides meeting at the corner are already walls, and once the slivers are collapsed only one edge remains. That edge is collapsed into a wall too, so the cell is enclosed from the start and becomes a dead cell with score 0. Collapsing it takes an edge away from the cell on the other side; if that leaves it with only one, collapsing continues until no cell has just one playable edge. The result does not depend on processing order. The only exception: when the whole board has just one playable edge left, it is kept, otherwise there would be no game to play.
6. **Random scores**: each cell is scored from a deterministic random stream separate from geometry generation; dead cells are recorded as 0 (the random number is still drawn, so other cells' scores are unaffected).

## Core library API

```cpp
#include "cells/core.hpp"

cells::BoardOptions options;
options.width = 1000.0;
options.height = 700.0;
options.minDistance = 48.0;
options.attempts = 30;
options.maxScore = 9;
options.seed = 12345;

cells::Board board = cells::buildBoard(options);
cells::Game game(std::move(board));

cells::MoveResult result = game.play(0);
if (result.status == cells::MoveStatus::Ok) {
    // result.closedCells / result.pointsGained / result.extraTurn
}
```

Key guarantees:

- `Cell::polygon` is a counter-clockwise ordered polygon; the number of rectangle border walls is recorded in `borderEdgeCount`, and the number of collapsed degenerate edges in `collapsedEdgeCount`.
- `Cell::polygonEdgeIds` corresponds one-to-one with `polygon`: playable edges give their edge id, walls and collapsed edges give `-1`; `Cell::isEnclosed()` uses it to decide exactly whether a cell is enclosed.
- `Cell::edgeIds` contains only playable edges, and no playable edge is shorter than `minimumPlayableEdgeLength()`; every `Edge` joins two different cells.
- Every cell has either 0 or at least 2 playable edges (except when the whole board has just one playable edge left), so no cell can be enclosed by the first move. A dead cell with 0 playable edges is closed from the start, has no owner and has a `Cell::score` of 0. Only the library answers whether a cell is dead (`Cell::dead()`, which Android obtains through the JNI `cellDead`); front ends do not infer it themselves, they just draw it gray without a score.
- `Board::totalScore()` returns the total score up for grabs in this game (the sum of all cell scores, with dead cells at 0); at the end of the game the two players' scores add up to it. Every "total score" shown by a front end comes from it.
- `Game` rejects out-of-range edges, already connected edges and moves after the game is over; a failed operation does not change the state.
- `Game::availableEdges()` can be used directly for hints or an AI.
- None of the geometry or rules code depends on Win32 or any windowing system.

## Tests

```powershell
ctest --test-dir build --output-on-failure
```

The tests are entirely windowless and cover:

- Poisson points lie inside the rectangle, respect the minimum spacing and are reproducible from a fixed seed;
- circumcenter filtering agrees with the kept flags;
- Voronoi cells tile the rectangle completely, and edges are shared by exactly two cells;
- border wall marking, and clipping with extreme aspect ratios and different radii;
- degenerate slivers have been collapsed, every playable edge is long enough, and no cell is unable to score because of an invisible edge;
- no cell can be enclosed by the first move: single-edge cells in corners and along the sides, and the cascades caused by collapsing, have all become dead cells; extremely narrow and tiny boards are still playable games;
- cell closure state matches a reference model that checks the polygon edge by edge;
- scoring, turn changes / extra turns, game end and conservation of the total score after every edge;
- `validateBoardOptions`: the default parameters are valid, out-of-range or illegal values are rejected, and every accepted parameter set builds a usable board;
- illegal operations do not change the state;
- a degenerate single-site board does not crash.

The simulation layer and the background computer opponent have their own `cells_mc_tests` and `cells_opponent_tests`.

## Fix log: edge and corner cells that were enclosed but did not score

**Symptom**: a very few cells along the border or in corners looked completely enclosed, yet still did not close or score after every visible edge around them had been connected.

**Root cause**: it was not "an edge falling outside the rectangle where it cannot be selected". The investigation simulated every board: connect only edges at least 1 screen pixel long, then see which cells were still open. Every board had 2–15 cells left over, and all of their remaining unconnected edges were **degenerate slivers shorter than one pixel**.

These slivers come from three nearly collinear sites (common with Poisson-disk sampling, especially near the rectangle's border): the two corresponding Voronoi vertices almost coincide, giving an edge 0.01–1.7 world units long, which is 0 pixels on screen and cannot be clicked. But the rules required "all playable edges to be connected", so the cell was forever missing that one invisible edge.

**Fix** ("collapsing" means treating it as a wall, not "connected by some player by default"):

1. When building the board, edges shorter than `minimumPlayableEdgeLength()` (= `minEdgeFraction · r`, default `0.12 · r` = 5.76 world units, about 3–4 screen pixels) are **collapsed into walls** (`collapseDegenerateEdges`). They are no longer playable edges (not in `Board::edges`, not in `Cell::edgeIds`, owned by no player), but they stay in the cell outline and are passed to the UI through `Board::collapsedSegments`, drawn in the "connected edge" style. (The threshold is the library option `BoardOptions::minEdgeFraction` (range 0–1, out-of-range values are rejected by `validateBoardOptions`). All platforms share the same implementation and differ only in the value passed in: a finger-operated UI cannot hit very short edges and needs a larger value than a mouse UI, for example `0.35` (which is what the Android version uses). This version used to guarantee that every cell kept at least one playable edge; it later turned out that this let the first player take a corner cell in a single move (see the next section), and the guarantee has been superseded.)
2. Closure is now decided by **checking the cell polygon edge by edge** (`Cell::polygonEdgeIds` + `Game::cellEnclosed`), which matches the enclosure seen on screen exactly and no longer relies on any counter.
3. The game ends only when "all playable edges are connected", at which point every cell is necessarily closed and every score has been claimed exactly once.
4. On the UI side, edges shorter than 10 px also get a square marker (in both SVG and Win32), so any remaining short edge can be seen and clicked.

**Regression test** (`testSliverEdgesCannotBlockScoring`): modeling "a player can only connect visible edges", it requires that no board be left with an open cell; with the fix disabled the test fails immediately (6/6 boards, 57 slivers).

## Fix log: cells one edge short, captured by the first move

**Symptom**: some corner cells needed only one edge to be connected to form a region with the two sides meeting at the corner, so the first player could score on the very first move.

**Root cause**: two sides of a corner cell are already walls. After slivers are collapsed into walls it may be left with only one playable edge (the "keep at least one" guarantee of the previous section is exactly what preserved it); in a few cases the corner has only one bisector to begin with. Over 10,000 boards, about 5% have such a corner cell at the desktop default (`0.12 · r`) and about 21% at Android's `0.35 · r`; when it occurs the first player gets about 5 points on average for free. The same thing can happen along the sides, but extremely rarely: long thin cells whose site hugs the wall, with the slanted edges at both ends each just under the threshold; 4 were found among about 13.7 million side cells.

**Fix**: like a sliver, this edge is marked as connected from the start and collapsed into a wall, so the cell is enclosed from the start and becomes a dead cell with score 0. Marking it takes an edge away from the cell on the other side; if that cell is left with only one, marking continues until there is no such cell (`collapseDegenerateEdges`). On extremely narrow or tiny boards whole chains of cells become dead one after another; when the whole board has just one playable edge left, it is kept. The library answers whether a cell is dead (`Cell::dead()`), and front ends rely only on that to draw it gray without a score, without inferring it themselves.

- Affected boards only gain marked edges: cell shapes, cell count and the other cells' scores are unchanged; boards without such cells are byte-for-byte identical.
- Dead cells are drawn gray without a score in both GUIs (Win32 and Android) and in the SVG export; the "x of y cells closed" count in the status bar includes them as closed.
- A dead cell's score cannot be claimed, so a game's total score is lower than before; there are on average about 0.05 (desktop default) to 0.23 (Android) dead cells per board.
- Old saves are replayed from the seed; if the board has changed the fingerprint does not match, and the game is simply not restored.

**Regression tests**: `testNoCellClosesOnTheFirstMove` (200 seeds for each of several sizes at both the default and `0.35` thresholds, verifying edge by edge that the first move encloses no cell) and `testNarrowAndTinyBoards` (cascades and extreme boards); both fail on the old code. There are also `testSingleEdgeCascadeAndSides` (fixed seeds with single-edge side cells and cascades at threshold `0.35`) and `testMinEdgeFraction` (the threshold option itself: default value, larger values collapse more, and no remaining edge is shorter than the threshold); and `testPlayoutWithDeadCells` (the simulation layer agrees with the rules on boards with dead cells, including phone boards at threshold `0.35`).

## Third party

The Delaunay triangulation uses [artem-ogre/CDT](https://github.com/artem-ogre/CDT) under its upstream MPL-2.0 license. It is included as a git submodule; after fetching it, the full source and license are in `third_party/CDT`.
