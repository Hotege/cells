package io.github.hotege.cells.engine;

import java.util.Objects;

/** The parameters of a board: w, h, r, k and n of the desktop program. */
public final class BoardParams {
    // The ranges of the desktop parameter editor.
    public static final double MIN_SIZE = 100;
    public static final double MAX_SIZE = 20000;
    public static final double MIN_RADIUS = 2;
    public static final double MAX_RADIUS = 5000;
    public static final int MAX_ATTEMPTS = 500;
    public static final int MAX_SCORE = 999;
    /**
     * Upper bound on width * height / radius^2, which limits a board to roughly
     * 4000 cells: as much as a phone draws and searches reasonably.
     */
    public static final double MAX_DENSITY = 6000;

    public enum Problem { SIZE, RADIUS, ATTEMPTS, SCORE, TOO_DENSE }

    /** Board sizes offered to the user; LARGE has the desktop default radius. */
    public enum Preset {
        SMALL(100), MEDIUM(70), LARGE(48);

        final double radius;

        Preset(double radius) {
            this.radius = radius;
        }
    }

    public final double width;
    public final double height;
    public final double radius;
    public final int attempts;
    public final int maxScore;

    public BoardParams(double width, double height, double radius, int attempts, int maxScore) {
        this.width = width;
        this.height = height;
        this.radius = radius;
        this.attempts = attempts;
        this.maxScore = maxScore;
    }

    public static BoardParams preset(Preset preset, boolean landscape) {
        double longSide = 1000;
        double shortSide = 700;
        return new BoardParams(landscape ? longSide : shortSide, landscape ? shortSide : longSide,
                preset.radius, 30, 9);
    }

    /** Null when a field is not a number. The ranges are checked by {@link #problem()}. */
    public static BoardParams parse(String width, String height, String radius, String attempts,
                                    String maxScore) {
        try {
            return new BoardParams(Double.parseDouble(width.trim()),
                    Double.parseDouble(height.trim()), Double.parseDouble(radius.trim()),
                    Integer.parseInt(attempts.trim()), Integer.parseInt(maxScore.trim()));
        } catch (NumberFormatException e) {
            return null;
        }
    }

    /** A preset turned to match the screen; other parameters stay as they are. */
    public BoardParams forScreen(boolean landscape) {
        for (Preset preset : Preset.values()) {
            if (equals(preset(preset, true)) || equals(preset(preset, false))) {
                return preset(preset, landscape);
            }
        }
        return this;
    }

    /** A dimension or radius as the user would type it. */
    public static String format(double value) {
        return value == Math.rint(value) && Math.abs(value) < 1e15
                ? Long.toString((long) value)
                : Double.toString(value);
    }

    /** Null when the parameters are acceptable. */
    public Problem problem() {
        // Written so that NaN fails.
        if (!(width >= MIN_SIZE && width <= MAX_SIZE && height >= MIN_SIZE && height <= MAX_SIZE)) {
            return Problem.SIZE;
        }
        if (!(radius >= MIN_RADIUS && radius <= MAX_RADIUS)) {
            return Problem.RADIUS;
        }
        if (attempts < 1 || attempts > MAX_ATTEMPTS) {
            return Problem.ATTEMPTS;
        }
        if (maxScore < 1 || maxScore > MAX_SCORE) {
            return Problem.SCORE;
        }
        if (width * height / (radius * radius) > MAX_DENSITY) {
            return Problem.TOO_DENSE;
        }
        return null;
    }

    @Override
    public boolean equals(Object other) {
        if (!(other instanceof BoardParams)) {
            return false;
        }
        BoardParams p = (BoardParams) other;
        return width == p.width && height == p.height && radius == p.radius
                && attempts == p.attempts && maxScore == p.maxScore;
    }

    @Override
    public int hashCode() {
        return Objects.hash(width, height, radius, attempts, maxScore);
    }
}
