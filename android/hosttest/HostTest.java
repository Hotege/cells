// Runs the app's native library and game logic on a desktop JVM; see run.sh.
// No device, no Android classes and no test framework.

import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.BoardParams;
import io.github.hotege.cells.engine.GameController;
import io.github.hotege.cells.engine.GameSession;
import io.github.hotege.cells.engine.GameState;
import io.github.hotege.cells.engine.MoveInfo;
import io.github.hotege.cells.engine.OpponentSettings;
import io.github.hotege.cells.engine.SavedGame;

import java.io.File;
import java.io.IOException;
import java.lang.ref.WeakReference;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Random;
import java.util.concurrent.Executor;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.function.BooleanSupplier;

public class HostTest {
    private static final BoardParams SMALL = BoardParams.preset(BoardParams.Preset.SMALL, false);
    private static final BoardParams MEDIUM = BoardParams.preset(BoardParams.Preset.MEDIUM, false);
    private static final BoardParams LARGE = BoardParams.preset(BoardParams.Preset.LARGE, true);
    private static final Runnable NOTHING = () -> {};

    private static int checks;
    private static int failures;

    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) {
            failures++;
            System.err.println("FAILED: " + what);
        }
    }

    private static void expectThrow(Class<? extends Throwable> type, Runnable body, String what) {
        try {
            body.run();
            check(false, what + ": nothing thrown");
        } catch (Throwable e) {
            check(type.isInstance(e), what + ": " + e);
        }
    }

    /** Stands in for the main thread of the app. */
    private static final class Loop implements Executor {
        private final LinkedBlockingQueue<Runnable> queue = new LinkedBlockingQueue<>();

        @Override
        public void execute(Runnable task) {
            queue.add(task);
        }

        boolean runUntil(BooleanSupplier done, long millis) {
            long deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(millis);
            while (!done.getAsBoolean()) {
                long left = deadline - System.nanoTime();
                if (left <= 0) {
                    return false;
                }
                try {
                    Runnable task = queue.poll(Math.min(left, 20_000_000L), TimeUnit.NANOSECONDS);
                    if (task != null) {
                        task.run();
                    }
                } catch (InterruptedException e) {
                    throw new AssertionError(e);
                }
            }
            return true;
        }

        void runFor(long millis) {
            runUntil(() -> false, millis);
        }
    }

    private static final class Recorder implements GameController.Listener {
        int changes;
        final List<String> errors = new ArrayList<>();

        @Override
        public void onGameChanged() {
            changes++;
        }

        @Override
        public void onComputerFailed(String message) {
            errors.add(message);
        }
    }

    private static int firstOpen(GameState state) {
        for (int i = 0; i < state.edgeConnected.length; i++) {
            if (!state.isConnected(i)) {
                return i;
            }
        }
        return -1;
    }

    private static void checkFinished(BoardData board, GameState state, String what) {
        check(state.over && state.remainingEdges == 0, what + ": finished");
        check(state.closedCells == board.cellCount(), what + ": every cell closed");
        check(state.score(1) + state.score(2) == board.totalScore(), what + ": scores add up");
        int expected = state.score(1) > state.score(2) ? 1 : state.score(2) > state.score(1) ? 2 : 0;
        check(state.winner == expected, what + ": winner");
    }

    private static void boards() {
        for (BoardParams params : new BoardParams[] {SMALL, MEDIUM, LARGE}) {
            try (GameSession game = GameSession.open(params, 12345, 1, NOTHING)) {
                BoardData b = game.board();
                System.out.printf("  %.0fx%.0f r=%.0f: %d sites, %d cells, %d edges%n", b.width,
                        b.height, b.radius, b.sites, b.cellCount(), b.edgeCount());
                check(b.width == (float) params.width && b.height == (float) params.height, "size");
                check(b.edgeCount() > 0 && b.edges.length == 4 * b.edgeCount(), "edges");
                check(b.cellOffsets.length == b.cellCount() + 1, "offsets");
                check(2 * b.cellOffsets[b.cellCount()] == b.polygonPoints.length, "points");
                check(b.cellLabels.length == 2 * b.cellCount(), "labels");
                check(b.walls.length % 4 == 0, "walls");
                boolean inside = true;
                for (int i = 0; i < b.polygonPoints.length; i += 2) {
                    inside &= b.polygonPoints[i] >= -0.01f && b.polygonPoints[i] <= b.width + 0.01f
                            && b.polygonPoints[i + 1] >= -0.01f
                            && b.polygonPoints[i + 1] <= b.height + 0.01f;
                }
                check(inside, "polygons inside the board");
                boolean scores = true;
                for (int score : b.cellScores) {
                    // 0 is a dead cell: closed from the start, nobody can claim it.
                    scores &= score >= 0 && score <= params.maxScore;
                }
                check(scores, "score range");
                check(b.totalScore() == Arrays.stream(b.cellScores).sum(),
                        "the library's total score");
                boolean deadFlags = b.cellDead.length == b.cellCount();
                for (int cell = 0; cell < b.cellCount() && deadFlags; cell++) {
                    deadFlags &= b.isDead(cell) == (b.cellScores[cell] == 0);
                }
                check(deadFlags, "the library's dead flag matches a score of 0");
                try (GameSession twin = GameSession.open(params, 12345, 2, NOTHING);
                     GameSession other = GameSession.open(params, 54321, 3, NOTHING)) {
                    check(Arrays.equals(b.edges, twin.board().edges)
                            && Arrays.equals(b.cellScores, twin.board().cellScores), "same seed");
                    check(!Arrays.equals(b.edges, other.board().edges), "other seed");
                }
            }
        }
        // The densest board the app accepts, and an extreme shape.
        BoardParams dense = new BoardParams(1200, 2000, 20, 30, 999);
        check(dense.problem() == null, "dense board accepted");
        long start = System.nanoTime();
        try (GameSession game = GameSession.open(dense, 7, 1, NOTHING)) {
            System.out.printf("  densest: %d cells, %d edges, built and copied in %d ms%n",
                    game.board().cellCount(), game.board().edgeCount(),
                    (System.nanoTime() - start) / 1_000_000);
        }
        try (GameSession game = GameSession.open(new BoardParams(100, 20000, 58, 30, 9), 7, 1,
                NOTHING)) {
            check(game.board().edgeCount() > 0, "thin board");
        }
    }

    private static void errors() {
        expectThrow(IllegalArgumentException.class,
                () -> GameSession.open(new BoardParams(0, 700, 48, 30, 9), 1, 1, NOTHING),
                "board without width");
        expectThrow(IllegalArgumentException.class,
                () -> GameSession.open(new BoardParams(700, 700, Double.NaN, 30, 9), 1, 1, NOTHING),
                "NaN radius");
        expectThrow(IllegalArgumentException.class,
                () -> GameSession.open(new BoardParams(100, 100, 5000, 30, 9), 1, 1, NOTHING),
                "board without edges");
        expectThrow(IllegalArgumentException.class,
                () -> GameSession.open(SMALL, 1, 1, null), "no runnable");
        GameSession game = GameSession.open(SMALL, 1, 1, NOTHING);
        expectThrow(IllegalArgumentException.class,
                () -> game.configure(OpponentSettings.defaults(), -1, 0), "negative threads");
        game.close();
        game.close();
        expectThrow(IllegalStateException.class, game::state, "use after close");
        expectThrow(IllegalStateException.class, () -> game.play(0), "play after close");
    }

    private static void moves() {
        try (GameSession game = GameSession.open(SMALL, 99, 1, NOTHING)) {
            game.configure(new OpponentSettings(false, false, OpponentSettings.GREEDY, 1), 1, 0);
            int edges = game.board().edgeCount();
            check(game.play(-1) == null && game.play(edges) == null, "invalid edges refused");
            MoveInfo move = game.play(0);
            check(move != null && !move.byComputer && move.player == 1 && move.edgeId == 0, "move");
            check(game.play(0) == null, "edge cannot be connected twice");
            check(game.state().remainingEdges == edges - 1 && game.state().isConnected(0), "state");
            int points = 0;
            while (!game.state().over) {
                MoveInfo next = game.play(firstOpen(game.state()));
                check(next != null, "next move");
                points += next.points;
            }
            checkFinished(game.board(), game.state(), "by hand");
            check(points + move.points == game.board().totalScore(), "points reported");
            int[] history = game.history();
            check(history.length == edges, "history");
            check(game.play(1) == null, "no moves after the end");

            try (GameSession copy = GameSession.open(SMALL, 99, 2, NOTHING)) {
                int[] broken = {history[0], history[1], history[0]};
                check(!copy.replay(broken) && copy.state().remainingEdges == edges
                        && copy.history().length == 0, "broken replay changes nothing");
                check(copy.replay(history), "replay");
                check(Arrays.equals(copy.state().cellOwners, game.state().cellOwners)
                        && copy.state().score(1) == game.state().score(1), "replayed position");
            }
            String svg = new String(game.svg(), StandardCharsets.UTF_8);
            check(svg.contains("<svg") && svg.trim().endsWith("</svg>"), "svg");
        }
    }

    private static void againstTheComputer() {
        for (int seat = 1; seat <= 2; seat++) {
            Loop loop = new Loop();
            Recorder recorder = new Recorder();
            OpponentSettings settings =
                    new OpponentSettings(seat == 1, seat == 2, OpponentSettings.SEARCH, 0.03);
            try (GameController c = new GameController(loop, 2, 0, settings)) {
                c.setListener(recorder);
                c.newGame(SMALL, 2024 + seat);
                check(!c.state().thinking, "no thinking while off screen");
                c.setForeground(true);
                int byComputer = 0;
                int byUser = 0;
                long rollouts = 0;
                while (!c.state().over) {
                    if (c.state().computersTurn) {
                        check(!c.play(firstOpen(c.state())), "user locked out");
                        int open = c.state().remainingEdges;
                        if (!loop.runUntil(() -> c.state().remainingEdges < open, 20_000)) {
                            check(false, "computer moves");
                            break;
                        }
                        byComputer++;
                        check(c.lastMove().byComputer && c.lastMove().player == seat, "its seat");
                        check(c.state().lastEdge == c.lastMove().edgeId, "last edge is the move");
                        rollouts += c.lastMove().rollouts;
                    } else {
                        int edge = firstOpen(c.state());
                        check(c.play(edge), "user moves");
                        check(c.state().lastEdge == edge, "last edge is the user's move");
                        byUser++;
                    }
                }
                checkFinished(c.board(), c.state(), "against the computer");
                check(byComputer + byUser == c.board().edgeCount(), "all moves counted");
                check(!c.state().thinking && !c.state().computersTurn, "computer idle at the end");
                check(rollouts > 0, "the search ran");
                int computer = c.state().score(seat);
                int user = c.state().score(3 - seat);
                System.out.printf("  seat %d: computer %d, first-open-edge player %d, %d playouts%n",
                        seat, computer, user, rollouts);
                check(computer > user, "the computer beats a careless player");
            }
            check(recorder.errors.isEmpty(), "no errors: " + recorder.errors);
        }
        for (int level : new int[] {OpponentSettings.RANDOM, OpponentSettings.GREEDY}) {
            Loop loop = new Loop();
            try (GameController c = new GameController(loop, 2, 0,
                    new OpponentSettings(true, true, level, 1))) {
                c.setForeground(true);
                c.newGame(SMALL, 5);
                check(loop.runUntil(() -> c.state().over, 30_000), "computer plays itself");
                checkFinished(c.board(), c.state(), "self play");
            }
        }
    }

    private static void twoPlayers() {
        Loop loop = new Loop();
        OpponentSettings humans = new OpponentSettings(false, false, OpponentSettings.SEARCH, 30);
        try (GameController c = new GameController(loop, 2, 0, humans)) {
            c.setListener(new Recorder());
            c.newGame(SMALL, 55);
            c.setForeground(true);
            check(!c.state().thinking && !c.state().computersTurn, "nobody thinks");
            int[] played = new int[2];
            int moves = 0;
            while (!c.state().over) {
                int mover = c.state().currentPlayer;
                int edge = firstOpen(c.state());
                check(c.play(edge), "player " + mover + " moves");
                check(!c.state().thinking && !c.state().computersTurn, "nobody thinks");
                check(!c.lastMove().byComputer && c.lastMove().player == mover, "move of " + mover);
                check(c.state().lastEdge == edge, "last edge is the move");
                check(c.state().over || c.state().currentPlayer
                        == (c.lastMove().extraTurn ? mover : 3 - mover), "turn passes on");
                played[mover - 1]++;
                moves++;
            }
            check(played[0] > 0 && played[1] > 0, "both players moved");
            check(moves == c.board().edgeCount() && c.movesMade() == moves, "every edge played");
            checkFinished(c.board(), c.state(), "two players");
            loop.runFor(100);
            check(!c.state().thinking, "still nobody thinks");
        }
    }

    private static void saving() {
        Loop loop = new Loop();
        OpponentSettings settings = new OpponentSettings(false, true, OpponentSettings.GREEDY, 3);
        String text;
        GameState before;
        try (GameController c = new GameController(loop, 2, 0, settings)) {
            c.setForeground(true);
            c.newGame(MEDIUM, -77);
            for (int i = 0; i < 40; i++) {
                if (c.state().computersTurn) {
                    int open = c.state().remainingEdges;
                    check(loop.runUntil(() -> c.state().remainingEdges < open, 5000), "reply");
                } else {
                    c.play(firstOpen(c.state()));
                }
            }
            c.setForeground(false);
            text = c.save().encode();
            before = c.state();
        }
        try (GameController c = new GameController(new Loop(), 2, 0, OpponentSettings.defaults())) {
            SavedGame saved = SavedGame.decode(text);
            check(c.restore(saved), "restore");
            check(Arrays.equals(c.state().edgeConnected, before.edgeConnected)
                    && Arrays.equals(c.state().cellOwners, before.cellOwners)
                    && c.state().currentPlayer == before.currentPlayer
                    && c.state().score(1) == before.score(1)
                    && c.state().score(2) == before.score(2), "restored position");
            check(c.opponent().level == OpponentSettings.GREEDY && c.opponent().seat2, "settings");
            check(c.seed() == -77 && c.params().equals(MEDIUM), "board");
            check(c.save().encode().equals(text), "saves the same again");
            SavedGame other = new SavedGame(saved.params, saved.seed, saved.opponent,
                    saved.edgeCount + 1, saved.totalScore, saved.moves());
            check(!c.restore(other) && c.save().encode().equals(text), "other board refused");
            SavedGame bad = new SavedGame(saved.params, saved.seed, saved.opponent,
                    saved.edgeCount, saved.totalScore, new int[] {1, 1});
            check(!c.restore(bad) && c.save().encode().equals(text), "impossible moves refused");
            check(!c.restore(null), "nothing to restore");
        }
    }

    private static void pausing() {
        Loop loop = new Loop();
        OpponentSettings slow = new OpponentSettings(true, true, OpponentSettings.SEARCH, 30);
        Recorder recorder = new Recorder();
        try (GameController c = new GameController(loop, 2, 0, slow)) {
            c.setListener(recorder);
            c.newGame(LARGE, 3);
            int edges = c.board().edgeCount();
            c.setForeground(true);
            check(c.state().thinking, "thinking on screen");
            loop.runFor(100);

            long start = System.nanoTime();
            c.setForeground(false);
            long stopMillis = (System.nanoTime() - start) / 1_000_000;
            check(stopMillis < 1000, "leaving the screen stops the search: " + stopMillis + " ms");
            check(!c.state().thinking, "idle off screen");

            c.setForeground(true);
            c.setHeld(true);
            check(!c.state().thinking, "idle while held");
            c.setHeld(false);
            check(c.state().thinking, "thinks again");

            start = System.nanoTime();
            c.newGame(SMALL, 4); // while the old game's search is running
            check((System.nanoTime() - start) / 1_000_000 < 1500, "new game does not wait");
            check(c.state().remainingEdges == c.board().edgeCount(), "fresh");
            loop.runFor(200);
            check(c.state().remainingEdges == c.board().edgeCount(), "old search is forgotten");

            c.setOpponent(new OpponentSettings(false, false, OpponentSettings.SEARCH, 30));
            check(!c.state().thinking && !c.state().computersTurn, "hand over to the user");
            check(c.play(0), "user moves");
            c.setOpponent(new OpponentSettings(true, true, OpponentSettings.GREEDY, 1));
            check(loop.runUntil(() -> c.state().over, 30_000), "computer takes over");
            check(edges > 0 && recorder.changes > 0, "listener called");
            check(recorder.errors.isEmpty(), "no errors: " + recorder.errors);
        }
        // A notification that arrives after the controller is gone.
        GameController gone = new GameController(loop, 1, 0,
                new OpponentSettings(true, true, OpponentSettings.RANDOM, 1));
        gone.setForeground(true);
        gone.newGame(SMALL, 8);
        sleep(100);
        gone.close();
        loop.runFor(100);
    }

    // Sessions destroyed at every stage of the computer's thinking.
    private static void stress() throws IOException {
        Random random = new Random(1);
        int[] woken = {0};
        Object lock = new Object();
        Runnable count = () -> {
            synchronized (lock) {
                woken[0]++;
            }
        };
        int threadsBefore = threadCount();
        for (int i = 0; i < 400; i++) {
            try (GameSession game = GameSession.open(SMALL, i, i, count)) {
                game.configure(new OpponentSettings(true, true, i % 3, 0.002), 1 + i % 4, 0);
                game.resume();
                if (i % 5 != 0) {
                    sleep(random.nextInt(5));
                }
                if (i % 2 == 0) {
                    game.update();
                    game.resume();
                }
            }
        }
        sleep(200);
        synchronized (lock) {
            System.out.println("  400 sessions, " + woken[0] + " notifications");
            check(woken[0] > 0, "worker threads reached Java");
        }
        int threadsAfter = threadCount();
        check(threadsBefore < 0 || threadsAfter <= threadsBefore + 8,
                "no threads left behind: " + threadsBefore + " -> " + threadsAfter);
    }

    private static void referencesAreReleased() {
        List<WeakReference<Runnable>> weak = new ArrayList<>();
        for (int i = 0; i < 20; i++) {
            int[] captured = {i};
            Runnable ready = () -> captured[0]++;
            try (GameSession game = GameSession.open(SMALL, i, i, ready)) {
                weak.add(new WeakReference<>(ready));
            }
        }
        for (int i = 0; i < 50 && weak.stream().anyMatch(w -> w.get() != null); i++) {
            System.gc();
            sleep(10);
        }
        check(weak.stream().allMatch(w -> w.get() == null), "global references deleted");
    }

    private static int threadCount() throws IOException {
        Path status = Path.of("/proc/self/status");
        if (!Files.exists(status)) {
            return -1;
        }
        for (String line : Files.readAllLines(status)) {
            if (line.startsWith("Threads:")) {
                return Integer.parseInt(line.substring(8).trim());
            }
        }
        return -1;
    }

    private static void sleep(long millis) {
        try {
            Thread.sleep(millis);
        } catch (InterruptedException e) {
            throw new AssertionError(e);
        }
    }

    public static void main(String[] args) throws Exception {
        System.out.println("boards");
        boards();
        System.out.println("errors");
        errors();
        System.out.println("moves");
        moves();
        System.out.println("against the computer");
        againstTheComputer();
        System.out.println("two players");
        twoPlayers();
        System.out.println("saving");
        saving();
        System.out.println("pausing");
        pausing();
        System.out.println("stress");
        stress();
        referencesAreReleased();
        System.out.println(checks + " checks, " + failures + " failures");
        System.exit(failures == 0 ? 0 : 1);
    }
}
