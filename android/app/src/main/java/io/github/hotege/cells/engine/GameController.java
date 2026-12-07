package io.github.hotege.cells.engine;

import java.util.Random;
import java.util.concurrent.Executor;

/**
 * The game as the screen sees it: the current session, the opponent settings and
 * the rules about when the computer may think. Use it from one thread only; the
 * executor must run its tasks on that thread.
 */
public final class GameController implements AutoCloseable {
    public interface Listener {
        /** The position, the settings or the computer's activity changed. */
        void onGameChanged();

        /** The computer could not move; it stays idle until the game or settings change. */
        void onComputerFailed(String message);
    }

    private final Executor thread;
    private final int searchThreads;
    private final int minMoveMillis;
    private final Random seeds = new Random();

    private Listener listener;
    private GameSession session;
    private int sessionId;
    private BoardParams params;
    private long seed;
    private OpponentSettings opponent;
    private GameState state;
    private MoveInfo lastMove;
    private boolean foreground;
    private boolean held;
    private boolean failed;

    /**
     * @param thread        runs the computer's notifications on the caller's thread
     * @param searchThreads threads of the move search, 0 for one per processor
     * @param minMoveMillis shortest time between computer moves, so that they can be followed
     */
    public GameController(Executor thread, int searchThreads, int minMoveMillis,
                          OpponentSettings opponent) {
        this.thread = thread;
        this.searchThreads = searchThreads;
        this.minMoveMillis = minMoveMillis;
        this.opponent = opponent;
    }

    public void setListener(Listener listener) {
        this.listener = listener;
    }

    /**
     * Replaces the game with a new one. When the board cannot be built the
     * exception of {@link GameSession#open} is passed on and nothing changes.
     */
    public void newGame(BoardParams newParams, long newSeed) {
        int id = sessionId + 1;
        install(open(newParams, newSeed, id), id, newParams, newSeed, opponent);
    }

    /** False, with nothing changed, when the saved game cannot be brought back. */
    public boolean restore(SavedGame saved) {
        if (saved == null) {
            return false;
        }
        int id = sessionId + 1;
        GameSession fresh;
        try {
            fresh = open(saved.params, saved.seed, id);
        } catch (IllegalArgumentException | IllegalStateException e) {
            return false;
        }
        BoardData board = fresh.board();
        if (board.edgeCount() != saved.edgeCount || board.totalScore() != saved.totalScore
                || !fresh.replay(saved.moves())) {
            fresh.close();
            return false;
        }
        install(fresh, id, saved.params, saved.seed, saved.opponent);
        return true;
    }

    public SavedGame save() {
        BoardData board = session.board();
        return new SavedGame(params, seed, opponent, board.edgeCount(), board.totalScore(),
                session.history());
    }

    public boolean hasGame() {
        return session != null;
    }

    public BoardData board() {
        return session.board();
    }

    public GameState state() {
        return state;
    }

    public BoardParams params() {
        return params;
    }

    public long seed() {
        return seed;
    }

    public OpponentSettings opponent() {
        return opponent;
    }

    /** The latest move since the game was started or restored, or null. */
    public MoveInfo lastMove() {
        return lastMove;
    }

    public int movesMade() {
        return session.board().edgeCount() - state.remainingEdges;
    }

    public byte[] svg() {
        return session.svg();
    }

    /** A move by the user; false when it was not allowed. */
    public boolean play(int edgeId) {
        if (session == null) {
            return false;
        }
        MoveInfo move = session.play(edgeId);
        if (move == null) {
            return false;
        }
        lastMove = move;
        resumeComputer();
        changed();
        return true;
    }

    public void setOpponent(OpponentSettings settings) {
        opponent = settings;
        failed = false;
        if (session != null) {
            session.configure(opponent, searchThreads, minMoveMillis);
            resumeComputer();
            changed();
        }
    }

    /** The computer only thinks while the game is on screen. */
    public void setForeground(boolean visible) {
        foreground = visible;
        pauseOrResume();
    }

    /** Pauses the computer, for example while a dialog is open. */
    public void setHeld(boolean hold) {
        held = hold;
        pauseOrResume();
    }

    @Override
    public void close() {
        sessionId++; // notifications still queued are ignored
        if (session != null) {
            session.close();
            session = null;
        }
    }

    private GameSession open(BoardParams p, long s, int id) {
        return GameSession.open(p, s, seeds.nextLong(),
                () -> thread.execute(() -> computerReady(id)));
    }

    private void install(GameSession fresh, int id, BoardParams p, long s,
                         OpponentSettings settings) {
        try {
            fresh.configure(settings, searchThreads, minMoveMillis);
        } catch (RuntimeException e) {
            fresh.close();
            throw e;
        }
        if (session != null) {
            session.close();
        }
        session = fresh;
        sessionId = id;
        params = p;
        seed = s;
        opponent = settings;
        lastMove = null;
        failed = false;
        resumeComputer();
        changed();
    }

    private void pauseOrResume() {
        if (session == null) {
            return;
        }
        if (foreground && !held) {
            resumeComputer();
        } else {
            session.stop();
        }
        changed();
    }

    private void resumeComputer() {
        if (session == null || !foreground || held || failed) {
            return;
        }
        try {
            session.resume();
        } catch (IllegalStateException e) {
            fail(e);
        }
    }

    private void computerReady(int id) {
        if (id != sessionId || session == null) {
            return; // about a game that is gone
        }
        MoveInfo move;
        try {
            move = session.update();
        } catch (IllegalStateException e) {
            fail(e);
            changed();
            return;
        }
        if (move != null) {
            lastMove = move;
        }
        resumeComputer();
        changed();
    }

    private void fail(RuntimeException e) {
        failed = true;
        if (listener != null) {
            listener.onComputerFailed(e.getMessage());
        }
    }

    private void changed() {
        state = session.state();
        if (listener != null) {
            listener.onGameChanged();
        }
    }
}
