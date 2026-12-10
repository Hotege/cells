package io.github.hotege.cells.engine;

/**
 * One game held by the native library, with its computer opponent. All calls
 * must come from one thread.
 */
public final class GameSession implements AutoCloseable {
    private long handle;
    private final BoardData board;

    private GameSession(long handle, BoardParams params) {
        this.handle = handle;
        double[] info = Native.boardInfo(handle);
        board = new BoardData((float) info[0], (float) info[1], (float) params.radius,
                (int) info[2], (int) info[3], (int) info[4], Native.edges(handle),
                Native.polygonPoints(handle),
                Native.cellOffsets(handle), Native.cellLabels(handle), Native.cellScores(handle),
                Native.cellDead(handle), Native.walls(handle));
    }

    /**
     * Builds a board and starts a game on it.
     *
     * @param ready run on a worker thread whenever a decision of the computer
     *              waits for {@link #update()}; it must only post a notification
     * @throws IllegalArgumentException when no board can be built
     * @throws IllegalStateException when the geometry cannot be constructed
     */
    public static GameSession open(BoardParams params, long seed, long opponentSeed,
                                   Runnable ready) {
        long handle = Native.create(params.width, params.height, params.radius, params.attempts,
                params.maxScore, seed, opponentSeed, ready);
        try {
            return new GameSession(handle, params);
        } catch (RuntimeException | Error e) {
            Native.destroy(handle);
            throw e;
        }
    }

    public BoardData board() {
        return board;
    }

    public GameState state() {
        long h = handle();
        return new GameState(Native.state(h), Native.edgeConnected(h), Native.cellOwners(h),
                Native.lastEdge(h));
    }

    /** All edges connected so far, in order. */
    public int[] history() {
        return Native.history(handle());
    }

    /** Plays recorded moves; false, with nothing changed, if one cannot be played. */
    public boolean replay(int[] moves) {
        return Native.replay(handle(), moves);
    }

    /** A move by the user; null when it was not made. */
    public MoveInfo play(int edgeId) {
        int[] result = Native.play(handle(), edgeId);
        return result == null || result[0] != 0 ? null : MoveInfo.byUser(result);
    }

    /** Sets up the opponent and drops its decision in progress; call resume() next. */
    public void configure(OpponentSettings settings, int threads, int minMoveMillis) {
        Native.configure(handle(), settings.seat1, settings.seat2, settings.level,
                settings.thinkSeconds, threads, minMoveMillis);
    }

    /** Lets the computer think if it is its turn and it is not already. */
    public void resume() {
        Native.resume(handle());
    }

    public void stop() {
        Native.stop(handle());
    }

    /** Plays the computer's finished decision; null when there is none. */
    public MoveInfo update() {
        double[] result = Native.update(handle());
        return result == null ? null : MoveInfo.byComputer(result);
    }

    /** The current position as an SVG document, UTF-8 encoded. */
    public byte[] svg() {
        return Native.svg(handle());
    }

    @Override
    public void close() {
        if (handle != 0) {
            long h = handle;
            handle = 0;
            Native.destroy(h);
        }
    }

    private long handle() {
        if (handle == 0) {
            throw new IllegalStateException("the session is closed");
        }
        return handle;
    }
}
