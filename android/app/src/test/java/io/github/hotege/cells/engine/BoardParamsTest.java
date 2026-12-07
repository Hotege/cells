package io.github.hotege.cells.engine;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;

import org.junit.Test;

public class BoardParamsTest {
    private static BoardParams of(double w, double h, double r, int k, int n) {
        return new BoardParams(w, h, r, k, n);
    }

    @Test
    public void presetsAreValidInBothOrientations() {
        for (BoardParams.Preset preset : BoardParams.Preset.values()) {
            assertNull(BoardParams.preset(preset, false).problem());
            assertNull(BoardParams.preset(preset, true).problem());
        }
    }

    @Test
    public void rangesAreChecked() {
        assertEquals(BoardParams.Problem.SIZE, of(99, 700, 48, 30, 9).problem());
        assertEquals(BoardParams.Problem.SIZE, of(700, 20001, 48, 30, 9).problem());
        assertEquals(BoardParams.Problem.SIZE, of(Double.NaN, 700, 48, 30, 9).problem());
        assertEquals(BoardParams.Problem.RADIUS, of(700, 700, 1, 30, 9).problem());
        assertEquals(BoardParams.Problem.RADIUS, of(700, 700, Double.NaN, 30, 9).problem());
        assertEquals(BoardParams.Problem.ATTEMPTS, of(700, 700, 48, 0, 9).problem());
        assertEquals(BoardParams.Problem.ATTEMPTS, of(700, 700, 48, 501, 9).problem());
        assertEquals(BoardParams.Problem.SCORE, of(700, 700, 48, 30, 1000).problem());
        assertEquals(BoardParams.Problem.TOO_DENSE, of(10000, 10000, 20, 30, 9).problem());
    }

    @Test
    public void parsingRejectsAnythingButNumbers() {
        assertEquals(of(700, 1000, 47.5, 30, 9),
                BoardParams.parse(" 700 ", "1000", "47.5", "30", "9"));
        assertNull(BoardParams.parse("", "1000", "48", "30", "9"));
        assertNull(BoardParams.parse("700", "1000", "48", "3.5", "9"));
        assertNull(BoardParams.parse("700", "1000", "48", "30", "nine"));
    }

    @Test
    public void onlyPresetsTurnWithTheScreen() {
        BoardParams portrait = BoardParams.preset(BoardParams.Preset.SMALL, false);
        BoardParams landscape = BoardParams.preset(BoardParams.Preset.SMALL, true);
        assertNotEquals(portrait, landscape);
        assertEquals(landscape, portrait.forScreen(true));
        assertEquals(portrait, landscape.forScreen(false));
        BoardParams custom = of(900, 400, 33, 30, 9);
        assertSame(custom, custom.forScreen(false));
    }

    @Test
    public void numbersAreFormattedAsTyped() {
        assertEquals("1000", BoardParams.format(1000));
        assertEquals("47.5", BoardParams.format(47.5));
    }
}
