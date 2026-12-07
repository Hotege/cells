package io.github.hotege.cells.engine;

/** A move that has just been made, by the user or by the computer. */
public final class MoveInfo {
    public final boolean byComputer;
    public final int player;
    public final int edgeId;
    public final int closedCells;
    public final int points;
    public final boolean extraTurn;
    public final boolean gameOver;

    // The remaining fields describe computer moves only.

    /** Edges and points of the computer's current turn, this move included. */
    public final int turnEdges;
    public final int turnPoints;
    /** One of the levels of {@link OpponentSettings}. */
    public final int level;
    /** Open edges the search chose between; 0 for the other levels. */
    public final int candidates;
    public final long rollouts;
    public final double seconds;
    /** Estimated final score difference, computer minus opponent. */
    public final double margin;

    private MoveInfo(boolean byComputer, int player, int edgeId, int closedCells, int points,
                     boolean extraTurn, boolean gameOver, int turnEdges, int turnPoints, int level,
                     int candidates, long rollouts, double seconds, double margin) {
        this.byComputer = byComputer;
        this.player = player;
        this.edgeId = edgeId;
        this.closedCells = closedCells;
        this.points = points;
        this.extraTurn = extraTurn;
        this.gameOver = gameOver;
        this.turnEdges = turnEdges;
        this.turnPoints = turnPoints;
        this.level = level;
        this.candidates = candidates;
        this.rollouts = rollouts;
        this.seconds = seconds;
        this.margin = margin;
    }

    /** From the layout written by the native function play(). */
    static MoveInfo byUser(int[] v) {
        return new MoveInfo(false, v[1], v[2], v[3], v[4], v[5] != 0, v[6] != 0, 0, 0, 0, 0, 0L,
                0.0, 0.0);
    }

    /** From the layout written by the native function update(). */
    static MoveInfo byComputer(double[] v) {
        return new MoveInfo(true, (int) v[0], (int) v[1], (int) v[2], (int) v[3], v[4] != 0,
                v[5] != 0, (int) v[6], (int) v[7], (int) v[8], (int) v[9], (long) v[10], v[11],
                v[12]);
    }
}
