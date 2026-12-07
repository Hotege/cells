package io.github.hotege.cells.engine;

/**
 * Everything needed to bring a game back after the process has ended. The board
 * is rebuilt from its parameters and seed and the moves are played again.
 */
public final class SavedGame {
    private static final String VERSION = "1";
    private static final int FIELDS = 14;

    public final BoardParams params;
    public final long seed;
    public final OpponentSettings opponent;
    /** Fingerprint of the board, in case a new build generates a different one. */
    public final int edgeCount;
    public final int totalScore;
    private final int[] moves;

    public SavedGame(BoardParams params, long seed, OpponentSettings opponent, int edgeCount,
                     int totalScore, int[] moves) {
        this.params = params;
        this.seed = seed;
        this.opponent = opponent;
        this.edgeCount = edgeCount;
        this.totalScore = totalScore;
        this.moves = moves.clone();
    }

    public int[] moves() {
        return moves.clone();
    }

    public String encode() {
        StringBuilder out = new StringBuilder(VERSION);
        Object[] head = {params.width, params.height, params.radius, params.attempts,
                params.maxScore, seed, opponent.seat1, opponent.seat2, opponent.level,
                opponent.thinkSeconds, edgeCount, totalScore};
        for (Object field : head) {
            out.append(';').append(field);
        }
        out.append(';');
        for (int i = 0; i < moves.length; i++) {
            if (i > 0) {
                out.append(',');
            }
            out.append(moves[i]);
        }
        return out.toString();
    }

    /** Null when the text is not a saved game. */
    public static SavedGame decode(String text) {
        if (text == null) {
            return null;
        }
        String[] f = text.split(";", -1);
        if (f.length != FIELDS || !f[0].equals(VERSION)) {
            return null;
        }
        try {
            BoardParams params = new BoardParams(Double.parseDouble(f[1]),
                    Double.parseDouble(f[2]), Double.parseDouble(f[3]), Integer.parseInt(f[4]),
                    Integer.parseInt(f[5]));
            if (params.problem() != null) {
                return null;
            }
            OpponentSettings opponent = new OpponentSettings(Boolean.parseBoolean(f[7]),
                    Boolean.parseBoolean(f[8]), Integer.parseInt(f[9]), Double.parseDouble(f[10]));
            String[] items = f[13].isEmpty() ? new String[0] : f[13].split(",", -1);
            int[] moves = new int[items.length];
            for (int i = 0; i < items.length; i++) {
                moves[i] = Integer.parseInt(items[i]);
            }
            return new SavedGame(params, Long.parseLong(f[6]), opponent, Integer.parseInt(f[11]),
                    Integer.parseInt(f[12]), moves);
        } catch (IllegalArgumentException e) { // includes NumberFormatException
            return null;
        }
    }
}
