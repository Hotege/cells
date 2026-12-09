package io.github.hotege.cells.engine;

/** Which seats the computer holds and how it plays. */
public final class OpponentSettings {
    public static final int RANDOM = 0;
    public static final int GREEDY = 1;
    public static final int SEARCH = 2;

    /** Offered limits of the search, in seconds per move. */
    private static final double[] THINK_CHOICES = {0.3, 1.0, 3.0, 10.0};

    /** The ways to share the two seats between people and the computer. */
    public static final int MODE_HUMAN_FIRST = 0;
    public static final int MODE_COMPUTER_FIRST = 1;
    public static final int MODE_TWO_PLAYERS = 2;
    public static final int MODE_WATCH = 3;

    public final boolean seat1;
    public final boolean seat2;
    public final int level;
    public final double thinkSeconds;

    public OpponentSettings(boolean seat1, boolean seat2, int level, double thinkSeconds) {
        if (level < RANDOM || level > SEARCH) {
            throw new IllegalArgumentException("unknown level: " + level);
        }
        if (!(thinkSeconds >= 0.001 && thinkSeconds <= 3600)) {
            throw new IllegalArgumentException("think time out of range: " + thinkSeconds);
        }
        this.seat1 = seat1;
        this.seat2 = seat2;
        this.level = level;
        this.thinkSeconds = thinkSeconds;
    }

    /** The user moves first against a searching computer. */
    public static OpponentSettings defaults() {
        return new OpponentSettings(false, true, SEARCH, 1.0);
    }

    public static double[] thinkChoices() {
        return THINK_CHOICES.clone();
    }

    /** The computer holds the seats of the given mode, a {@code MODE_} constant. */
    public static OpponentSettings of(int mode, int level, double thinkSeconds) {
        switch (mode) {
            case MODE_HUMAN_FIRST:
                return new OpponentSettings(false, true, level, thinkSeconds);
            case MODE_COMPUTER_FIRST:
                return new OpponentSettings(true, false, level, thinkSeconds);
            case MODE_TWO_PLAYERS:
                return new OpponentSettings(false, false, level, thinkSeconds);
            case MODE_WATCH:
                return new OpponentSettings(true, true, level, thinkSeconds);
            default:
                throw new IllegalArgumentException("unknown mode: " + mode);
        }
    }

    /** One of the {@code MODE_} constants. */
    public int mode() {
        if (seat1) {
            return seat2 ? MODE_WATCH : MODE_COMPUTER_FIRST;
        }
        return seat2 ? MODE_HUMAN_FIRST : MODE_TWO_PLAYERS;
    }

    public boolean plays(int player) {
        return (player == 1 && seat1) || (player == 2 && seat2);
    }

    public OpponentSettings withSeatToggled(int player) {
        return new OpponentSettings(player == 1 ? !seat1 : seat1, player == 2 ? !seat2 : seat2,
                level, thinkSeconds);
    }
}
