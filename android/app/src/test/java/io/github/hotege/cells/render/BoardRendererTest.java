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
        int markers;

        @Override
        public void fillPolygon(float[] xy, int count, int color) {
            fills.add(color);
        }

        @Override
        public void line(float x1, float y1, float x2, float y2, float width, int color) {
            lines.add(color);
        }

        @Override
        public void marker(float x, float y, float half, int color) {
            markers++;
        }

        @Override
        public void strokeRect(float l, float t, float r, float b, float width, int color) {}

        @Override
        public void text(String text, float x, float y, float size, int color) {
            texts.add(text);
        }
    }

    // Two square cells side by side with the edge between them, plus a very short edge.
    private static BoardData board() {
        return new BoardData(200, 100, 60, 2, 0,
                new float[] {100, 0, 100, 100, 10, 10, 11, 10},
                new float[] {0, 0, 100, 0, 100, 100, 0, 100, 100, 0, 200, 0, 200, 100, 100, 100},
                new int[] {0, 4, 8}, new float[] {50, 50, 150, 50}, new int[] {7, 3},
                new float[0]);
    }

    private static Recorder draw(GameState state, float width, float height, int highlight) {
        Viewport view = new Viewport();
        view.setSizes(width, height, 200, 100, 0, 10);
        Recorder recorder = new Recorder();
        new BoardRenderer(1).draw(recorder, board(), state, view, highlight);
        return recorder;
    }

    @Test
    public void ownersColourTheCellsAndScoresAreShown() {
        Recorder r = draw(TestStates.of(new byte[2], new byte[] {1, 2}), 400, 200, -1);
        assertEquals(List.of(BoardRenderer.FILL_PLAYER1, BoardRenderer.FILL_PLAYER2), r.fills);
        assertEquals(List.of("7", "3"), r.texts);
        assertEquals(List.of(BoardRenderer.OPEN_EDGE, BoardRenderer.OPEN_EDGE), r.lines);
        assertEquals(1, r.markers); // the short edge
    }

    @Test
    public void connectedRecentAndChosenEdgesStandOut() {
        Recorder r = draw(TestStates.of(new byte[] {1, 0}, new byte[2], 0), 400, 200, 1);
        assertEquals(List.of(BoardRenderer.OPEN_EDGE, BoardRenderer.CONNECTED_EDGE,
                BoardRenderer.COMPUTER_EDGE, BoardRenderer.HIGHLIGHT_EDGE), r.lines);
        Recorder connected = draw(TestStates.of(new byte[] {1, 0}, new byte[2]), 400, 200, 0);
        assertFalse(connected.lines.contains(BoardRenderer.HIGHLIGHT_EDGE));
    }

    @Test
    public void aBoardShownVerySmallHasNeitherScoresNorMarkers() {
        Recorder r = draw(TestStates.of(new byte[2], new byte[2]), 20, 10, -1);
        assertTrue(r.texts.isEmpty());
        assertEquals(0, r.markers);
        assertEquals(2, r.fills.size());
    }
}
