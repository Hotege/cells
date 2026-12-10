package io.github.hotege.cells.render;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.util.ArrayList;
import java.util.List;

import org.junit.Test;

import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.GameState;
import io.github.hotege.cells.engine.TestStates;

public class BoardRendererTest {
    private static final class Recorder implements Painter {
        final List<Integer> fills = new ArrayList<>();
        final List<Integer> lines = new ArrayList<>();
        final List<String> texts = new ArrayList<>();
        /** One entry per call of segments(), the dashes of that call. */
        final List<float[]> dashes = new ArrayList<>();
        final List<Integer> dashColors = new ArrayList<>();

        @Override
        public void fillPolygon(float[] xy, int count, int color) {
            fills.add(color);
        }

        @Override
        public void line(float x1, float y1, float x2, float y2, float width, int color) {
            lines.add(color);
        }

        @Override
        public void segments(float[] xy, int count, float width, int color) {
            dashes.add(java.util.Arrays.copyOf(xy, 4 * count));
            dashColors.add(color);
        }

        @Override
        public void strokeRect(float l, float t, float r, float b, float width, int color) {}

        @Override
        public void text(String text, float x, float y, float size, int color) {
            texts.add(text);
        }
    }

    // Two square cells side by side with the edge between them, plus a very short edge.
    private static BoardData board(int... scores) {
        byte[] dead = new byte[scores.length];
        for (int i = 0; i < scores.length; i++) {
            dead[i] = (byte) (scores[i] == 0 ? 1 : 0); // the library says which cells are dead
        }
        int total = 0;
        for (int score : scores) {
            total += score;
        }
        return new BoardData(200, 100, 60, 2, 0, total,
                new float[] {100, 0, 100, 100, 10, 10, 11, 10},
                new float[] {0, 0, 100, 0, 100, 100, 0, 100, 100, 0, 200, 0, 200, 100, 100, 100},
                new int[] {0, 4, 8}, new float[] {50, 50, 150, 50}, scores, dead,
                new float[0]);
    }

    private static Recorder draw(GameState state, float width, float height, int highlight) {
        return draw(board(7, 3), state, width, height, highlight);
    }

    private static Recorder draw(BoardData board, GameState state, float width, float height,
                                 int highlight) {
        Viewport view = new Viewport();
        view.setSizes(width, height, 200, 100, 0, 10);
        Recorder recorder = new Recorder();
        new BoardRenderer(1).draw(recorder, board, state, view, highlight);
        return recorder;
    }

    @Test
    public void aDeadCellIsGreyAndShowsNoScore() {
        // Cell 0 has no playable edge and is worth nothing; cell 1 is still open.
        Recorder r = draw(board(0, 3), TestStates.of(new byte[2], new byte[2]), 400, 200, -1);
        assertEquals(List.of(BoardRenderer.FILL_DEAD, BoardRenderer.FILL_OPEN), r.fills);
        assertEquals(List.of("3"), r.texts);
    }

    @Test
    public void anOwnedCellKeepsItsOwnersColour() {
        Recorder r = draw(board(0, 3), TestStates.of(new byte[2], new byte[] {0, 2}), 400, 200, -1);
        assertEquals(List.of(BoardRenderer.FILL_DEAD, BoardRenderer.FILL_PLAYER2), r.fills);
    }

    @Test
    public void ownersColourTheCellsAndScoresAreShown() {
        Recorder r = draw(TestStates.of(new byte[2], new byte[] {1, 2}), 400, 200, -1);
        assertEquals(List.of(BoardRenderer.FILL_PLAYER1, BoardRenderer.FILL_PLAYER2), r.fills);
        assertEquals(List.of("7", "3"), r.texts);
        // The long open edge is dashed, the very short one solid.
        assertEquals(List.of(BoardRenderer.OPEN_EDGE), r.lines);
        assertEquals(List.of(BoardRenderer.OPEN_EDGE), r.dashColors);
    }

    @Test
    public void anOpenEdgeIsDrawnAsEvenDashesBetweenItsEnds() {
        Recorder r = draw(TestStates.of(new byte[2], new byte[2]), 400, 200, -1);
        float[] d = r.dashes.get(0);
        int count = d.length / 4;
        assertTrue(count > 5);
        // The edge runs from (200, 0) to (200, 200) on the screen.
        assertEquals(200, d[0], 1e-3);
        assertEquals(0, d[1], 1e-3);
        assertEquals(200, d[4 * count - 2], 1e-3);
        assertEquals(200, d[4 * count - 1], 1e-3);
        float dash = d[3] - d[1];
        float gap = d[5] - d[3];
        assertTrue(dash >= 4.5f && gap >= 3f);
        for (int i = 0; i < count; i++) {
            assertEquals(200, d[4 * i], 1e-3);
            assertEquals(200, d[4 * i + 2], 1e-3);
            assertEquals(dash, d[4 * i + 3] - d[4 * i + 1], 1e-2);
            if (i > 0) {
                assertEquals(gap, d[4 * i + 1] - d[4 * i - 1], 1e-2);
            }
        }
    }

    @Test
    public void connectedEdgesAreNotDashed() {
        Recorder r = draw(TestStates.of(new byte[] {1, 1}, new byte[2]), 400, 200, -1);
        assertTrue(r.dashes.isEmpty());
        assertEquals(List.of(BoardRenderer.CONNECTED_EDGE, BoardRenderer.CONNECTED_EDGE), r.lines);
    }

    @Test
    public void onlyTheLastEdgeStandsOut() {
        Recorder none = draw(TestStates.of(new byte[] {1, 1}, new byte[2]), 400, 200, -1);
        assertFalse(none.lines.contains(BoardRenderer.LAST_EDGE));
        Recorder r = draw(TestStates.of(new byte[] {1, 1}, new byte[2], 1), 400, 200, -1);
        int marked = 0;
        for (int color : r.lines) {
            if (color == BoardRenderer.LAST_EDGE) {
                marked++;
            }
        }
        assertEquals(1, marked);
    }

    @Test
    public void connectedLastAndChosenEdgesStandOut() {
        Recorder r = draw(TestStates.of(new byte[] {1, 0}, new byte[2], 0), 400, 200, 1);
        assertEquals(List.of(BoardRenderer.OPEN_EDGE, BoardRenderer.CONNECTED_EDGE,
                BoardRenderer.LAST_EDGE_RIM, BoardRenderer.LAST_EDGE, BoardRenderer.HIGHLIGHT_EDGE),
                r.lines);
        Recorder connected = draw(TestStates.of(new byte[] {1, 0}, new byte[2]), 400, 200, 0);
        assertFalse(connected.lines.contains(BoardRenderer.HIGHLIGHT_EDGE));
    }

    @Test
    public void aBoardShownVerySmallHasNoScores() {
        Recorder r = draw(TestStates.of(new byte[2], new byte[2]), 20, 10, -1);
        assertTrue(r.texts.isEmpty());
        assertEquals(2, r.fills.size());
    }
}
