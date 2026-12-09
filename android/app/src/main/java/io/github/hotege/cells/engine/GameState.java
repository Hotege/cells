package io.github.hotege.cells.engine;

/** A snapshot of a running game. The arrays must not be modified. */
public final class GameState {
    public final int currentPlayer;
    private final int score1;
    private final int score2;
    public final int remainingEdges;
    public final int closedCells;
    public final boolean over;
    /** 0 for a draw, 1 or 2 for a winner, -1 while the game is running. */
    public final int winner;
    public final boolean thinking;
    /** The game waits for the computer, so the user cannot move. */
    public final boolean computersTurn;
    /** Per edge: non-zero when connected. */
    public final byte[] edgeConnected;
    /** Per cell: 0 when unclaimed, otherwise the player who closed it. */
    public final byte[] cellOwners;
    /** The edge connected last, by either player, or -1 before the first move. */
    public final int lastEdge;

    /** {@code header} has the layout written by the native function state(). */
    GameState(int[] header, byte[] edgeConnected, byte[] cellOwners, int lastEdge) {
        currentPlayer = header[0];
        score1 = header[1];
        score2 = header[2];
        remainingEdges = header[3];
        closedCells = header[4];
        over = header[5] != 0;
        winner = header[6];
        thinking = header[7] != 0;
        computersTurn = header[8] != 0;
        this.edgeConnected = edgeConnected;
        this.cellOwners = cellOwners;
        this.lastEdge = lastEdge;
    }

    public int score(int player) {
        return player == 1 ? score1 : player == 2 ? score2 : 0;
    }

    public boolean isConnected(int edgeId) {
        return edgeConnected[edgeId] != 0;
    }

    /** True when the user may connect an edge now. */
    public boolean acceptsInput() {
        return !over && !computersTurn;
    }
}
