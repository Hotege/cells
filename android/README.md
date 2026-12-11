# Cells for Android

Cells for phones: board generation, rules and the computer opponent are the C++ code in this repository (`cells_core` and `cells_mc`, with no modifications); only the UI is new.

- Tap an edge to connect it; closing a cell scores and lets you move again. The rules are exactly the same as on the desktop.
- Pinch to zoom, drag to pan. When edges are too close together for one finger to pick reliably, the first tap only marks the most likely one (orange) and a second tap connects it; the "More" menu lets you require confirmation for every move.
- Four game modes (the "Opponent" button at the bottom): against the computer (you move first or the computer does), **two players** (two people take turns tapping on the same device, and the UI says whose turn it is), and computer against computer (watch). You can also tap the "Human / Computer" label on a player card to switch that seat directly.
- Computer opponent: random / greedy / Monte Carlo search, thinking 0.3 / 1 / 3 / 10 seconds per move; these settings are grayed out in two-player mode. The computer thinks only while the app is visible and no dialog is open.
- Open edges are drawn dashed (edges too short for two dashes are solid), connected edges are solid. The edge connected last (whoever played it; during a run of computer moves only the final one) is marked in bright green with a white rim; an edge awaiting confirmation is orange.
- Board parameters (w, h, r, k, n) are adjustable, with Small / Medium / Large presets; portrait or landscape sizes are chosen from the screen orientation. Changing parameters keeps the current seed, which makes comparison easy.
- Edges too short to hit with a finger are treated as already-connected walls when the board is built: the length threshold is `0.35 · r` (the desktop default is `0.12 · r`). With the whole board shown on a phone, the shortest edge is about 8dp with the Large preset and about 12dp with Medium, and about 15% of edges become walls as a result (previously about 5%). To adjust it, change `kMinEdgeFraction` in `app/src/main/cpp/session.hpp`; after a change old saves fail validation and are simply not restored, without errors.
- A cell with only one playable edge left after collapsing (mostly in corners, about one in every five boards) could be enclosed in one move, a free capture for the first player, so that edge is also marked as connected from the start and the cell becomes a gray "dead cell": enclosed from the start, with no score shown, and claimable by nobody. Marking may cascade to neighboring cells until no cell has just one edge. The C++ library answers whether a cell is dead (`Cell::dead()`, obtained through the JNI `cellDead`); the UI does not infer it itself.
- The game is saved automatically and resumes the next time you open the app (the save holds the seed, parameters and move sequence, and the board is verified on restore).
- The current position can be exported as SVG; the UI is available in Chinese and English.
- No permissions required, no networking code, no third-party runtime dependencies (androidx is not used).

## Building

Requirements: JDK 17 or newer, the Android SDK (platform 36), NDK `28.2.13676358` and CMake `3.22.1`. The last three are installed with Android Studio's SDK Manager; when building from the command line, Gradle also downloads them automatically if the licenses have been accepted.

CDT is a git submodule, so fetch it first:

```bash
git submodule update --init
```

Then do either of the following:

- Open the `android/` directory in Android Studio and run `app`.
- From the command line:

  ```bash
  cd android
  ./gradlew assembleDebug        # produces app/build/outputs/apk/debug/app-debug.apk
  ./gradlew testDebugUnitTest    # JVM unit tests
  ```

The APK contains the `arm64-v8a`, `armeabi-v7a` and `x86_64` ABIs, with `minSdk 24` (Android 7.0) and `targetSdk 36`. By default there is only a debug-signed package; for a release you need to configure release signing yourself.

`.github/workflows/android.yml` in the repository runs the same steps on GitHub Actions and uploads the debug APK as a build artifact.

> **Status**: the first run of `.github/workflows/android.yml` on GitHub Actions succeeded: Gradle 9.6 / AGP 9.5.3 / NDK 28 built a debug APK for all three ABIs, and both the desktop integration test and the JVM unit tests passed. **It has not yet been run on a real device or an emulator**: nobody has seen how the UI actually looks, how touch feels, or the insets under edge-to-edge display, so please check these first after installing.

## Testing without the Android SDK

```bash
android/hosttest/run.sh            # needs JDK 17+, CMake and a C++17 compiler
```

It loads the same JNI library in a desktop JVM (with `-Xcheck:jni` enabled; any JNI warning is a failure) and checks one by one that boards of various sizes can be built, that moves and state stay consistent over a game, that the computer can move and beats a player who moves at random, save/restore, pause and resume, and repeated creation and destruction of 400 sessions (checking that global references do not leak).

`testDebugUnitTest` tests the parts that do not depend on Android classes: parameter validation, save encoding, viewport and zoom, edge picking and the second tap, and board drawing.

## Code structure

```text
android/
  app/src/main/cpp/
    CMakeLists.txt       Includes the repository root's CMake project as a subdirectory, building only cells_mc and the JNI library
    session.hpp          One game: board + match + computer opponent (reuses apps/opponent.hpp)
    jni_bridge.cpp       JNI entry points; C++ exceptions become Java exceptions, background threads call back to the main thread
  app/src/main/java/io/github/hotege/cells/
    engine/              Game model on the Java side: board data, state, parameters, saves, GameController
    render/              Drawing and gesture logic (no Android classes, so it can be tested on the JVM)
    ui/                  Activity, BoardView and the bridge to android.graphics
  app/src/test/          JVM unit tests
  hosttest/              JNI integration test on a desktop JVM
```

Key points:

- **Threads**: the search runs on a C++ thread; when the computer finishes a move, a JNI callback posts a notification to the main thread, and `GameController` fetches the result. Stale notifications (the game has changed or the UI has been destroyed) are discarded by sequence number. Apart from this, all Java code is used only on the main thread.
- **Rotation and split screen**: the Activity handles configuration changes such as size, orientation, font and dark mode itself and swaps the layout in place, so the computer is not interrupted; if the system does recreate the process, the save brings the game back.
- **Rendering**: each redraw draws only the cells, edges and scores on screen, skipping off-screen ones by bounding box; scores are not drawn when cells are too small and appear after zooming in.
- **Numerical consistency**: so that the same seed produces the same board on different ABIs, the native library is always built with `-O3 -ffp-contract=off`.

## Limitations

- When building `armeabi-v7a`, the compiler gives 3 warnings about CDT's `#pragma float_control` (32-bit ARM does not support the directive). The project does not use `-ffast-math`, so floating point already has precise semantics; the directive is only a safeguard in CDT and the warnings can be ignored.
- Single screen; no online play, undo or replay.
- Boards that are too dense (`w·h/r² > 6000`) are rejected to avoid very slow board construction on a phone; close to that limit (a few thousand cells), every redraw has to draw everything when zoomed out to the whole board, so panning and zooming may not be smooth.
- SVG export relies on the system file picker (`ACTION_CREATE_DOCUMENT`).

## License

The app code is under the same terms as the rest of the repository. The Delaunay triangulation uses [CDT](https://github.com/artem-ogre/CDT) (MPL-2.0, source in `third_party/CDT`); the "About this board" dialog says so too.
