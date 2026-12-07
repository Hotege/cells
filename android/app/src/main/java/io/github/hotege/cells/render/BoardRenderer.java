package io.github.hotege.cells.render;

import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.GameState;

/**
 * Draws a position with the colours of the desktop window: connected edges are
 * all alike, only the cell fill says who owns a cell, and the computer's latest
 * turn stands out.
 */
public final class BoardRenderer {
    static final int FILL_OPEN = 0xfff8fafc;
    static final int FILL_PLAYER1 = 0xfffbe1dc;
    static final int FILL_PLAYER2 = 0xffdce8ff;
    static final int OPEN_EDGE = 0xff96a3b2;
    static final int CONNECTED_EDGE = 0xff40566e;
    static final int HIGHLIGHT_EDGE = 0xfff2994a;
    static final int COMPUTER_EDGE = 0xff9b51e0;
    static final int BORDER = 0xff27384a;
    static final int SCORE = 0xff344255;

    private final float density;
    private float[] polygon = new float[64];
    private float markerBelow;

    /** @param density pixels per density independent pixel */
    public BoardRenderer(float density) {
        this.density = density;
    }

    /** @param highlight an edge to mark as chosen but not yet connected, or -1 */
    public void draw(Painter painter, BoardData board, GameState state, Viewport view,
                     int highlight) {
        float cellSize = board.radius * view.scale(); // roughly, in pixels
        // Edges much shorter than their cells get a square, so that they can be
        // seen and tapped. Not on a board so small that the squares would merge.
        markerBelow = cellSize < 20 * density ? 0 : Math.min(8 * density, 0.3f * cellSize);
        // Lines grow a little when zoomed in and thin out on dense boards.
        float weight = density * (float) Math.min(1.6, Math.sqrt(view.zoom()))
                * Math.max(0.4f, Math.min(1f, cellSize / (26 * density)));

        drawCells(painter, board, state, view);

        for (int i = 0; i + 3 < board.walls.length; i += 4) {
            edge(painter, board.walls, i, view, 3.2f * weight, CONNECTED_EDGE);
        }
        for (int id = 0; id < board.edgeCount(); id++) {
            if (!state.isConnected(id)) {
                edge(painter, board.edges, 4 * id, view, 1.6f * weight, OPEN_EDGE);
            }
        }
        for (int id = 0; id < board.edgeCount(); id++) {
            if (state.isConnected(id)) {
                edge(painter, board.edges, 4 * id, view, 3.2f * weight, CONNECTED_EDGE);
            }
        }
        for (int id : state.recentEdges) {
            edge(painter, board.edges, 4 * id, view, 4.2f * weight, COMPUTER_EDGE);
        }
        if (highlight >= 0 && highlight < board.edgeCount() && !state.isConnected(highlight)) {
            edge(painter, board.edges, 4 * highlight, view, 5.5f * weight, HIGHLIGHT_EDGE);
        }

        painter.strokeRect(view.screenX(0), view.screenY(0), view.screenX(board.width),
                view.screenY(board.height), 3 * weight, BORDER);

        drawScores(painter, board, view, Math.min(15 * density * (float) Math.min(1.4,
                Math.sqrt(view.zoom())), 0.46f * cellSize));
    }

    private void drawCells(Painter painter, BoardData board, GameState state, Viewport view) {
        for (int cell = 0; cell < board.cellCount(); cell++) {
            int first = board.cellOffsets[cell];
            int count = board.cellOffsets[cell + 1] - first;
            if (count < 3) {
                continue;
            }
            if (polygon.length < 2 * count) {
                polygon = new float[4 * count];
            }
            float minX = Float.MAX_VALUE;
            float minY = Float.MAX_VALUE;
            float maxX = -Float.MAX_VALUE;
            float maxY = -Float.MAX_VALUE;
            for (int i = 0; i < count; i++) {
                float x = view.screenX(board.polygonPoints[2 * (first + i)]);
                float y = view.screenY(board.polygonPoints[2 * (first + i) + 1]);
                polygon[2 * i] = x;
                polygon[2 * i + 1] = y;
                minX = Math.min(minX, x);
                minY = Math.min(minY, y);
                maxX = Math.max(maxX, x);
                maxY = Math.max(maxY, y);
            }
            if (maxX < 0 || maxY < 0 || minX > view.viewWidth() || minY > view.viewHeight()) {
                continue;
            }
            int owner = state.cellOwners[cell];
            painter.fillPolygon(polygon, count,
                    owner == 1 ? FILL_PLAYER1 : owner == 2 ? FILL_PLAYER2 : FILL_OPEN);
        }
    }

    private void edge(Painter painter, float[] segments, int at, Viewport view, float width,
                      int color) {
        float x1 = view.screenX(segments[at]);
        float y1 = view.screenY(segments[at + 1]);
        float x2 = view.screenX(segments[at + 2]);
        float y2 = view.screenY(segments[at + 3]);
        float reach = 8 * density;
        if (Math.max(x1, x2) < -reach || Math.max(y1, y2) < -reach
                || Math.min(x1, x2) > view.viewWidth() + reach
                || Math.min(y1, y2) > view.viewHeight() + reach) {
            return;
        }
        painter.line(x1, y1, x2, y2, width, color);
        if (Math.hypot(x2 - x1, y2 - y1) < markerBelow) {
            painter.marker((x1 + x2) / 2, (y1 + y2) / 2, Math.max(2 * density, 0.8f * width),
                    color);
        }
    }

    private void drawScores(Painter painter, BoardData board, Viewport view, float size) {
        if (size < 5 * density) {
            return; // unreadable; zooming in brings them back
        }
        float margin = 0.8f * size;
        float left = view.screenX(0) + margin;
        float right = view.screenX(board.width) - margin;
        float top = view.screenY(0) + margin;
        float bottom = view.screenY(board.height) - margin;
        for (int cell = 0; cell < board.cellCount(); cell++) {
            float x = Math.max(left, Math.min(right, view.screenX(board.cellLabels[2 * cell])));
            float y = Math.max(top, Math.min(bottom, view.screenY(board.cellLabels[2 * cell + 1])));
            if (x < -size || y < -size || x > view.viewWidth() + size
                    || y > view.viewHeight() + size) {
                continue;
            }
            painter.text(Integer.toString(board.cellScores[cell]), x, y, size, SCORE);
        }
    }
}
