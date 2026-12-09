package io.github.hotege.cells.render;

import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.GameState;

/**
 * Draws a position: connected edges are solid and all alike, open edges are
 * dashed, only the cell fill says who owns a cell, and the edge connected last
 * stands out. A cell worth 0 points has no playable edge: it is grey and shows no
 * score.
 */
public final class BoardRenderer {
    static final int FILL_OPEN = 0xfff8fafc;
    static final int FILL_PLAYER1 = 0xfffbe1dc;
    static final int FILL_PLAYER2 = 0xffdce8ff;
    /** A cell worth 0 points: closed from the start, nobody can claim it. */
    static final int FILL_DEAD = 0xffe2e6eb;
    static final int OPEN_EDGE = 0xff96a3b2;
    static final int CONNECTED_EDGE = 0xff40566e;
    static final int HIGHLIGHT_EDGE = 0xfff2994a;
    static final int LAST_EDGE = 0xff00b050;
    static final int LAST_EDGE_RIM = 0xffffffff;
    static final int BORDER = 0xff27384a;
    static final int SCORE = 0xff344255;

    private final float density;
    private float[] polygon = new float[64];
    /** Dashes of the open edges, four numbers each, drawn in one go. */
    private float[] dashes = new float[256];
    private int dashCount;

    /** @param density pixels per density independent pixel */
    public BoardRenderer(float density) {
        this.density = density;
    }

    /** @param highlight an edge to mark as chosen but not yet connected, or -1 */
    public void draw(Painter painter, BoardData board, GameState state, Viewport view,
                     int highlight) {
        float cellSize = board.radius * view.scale(); // roughly, in pixels
        // Lines grow a little when zoomed in and thin out on dense boards.
        float weight = density * (float) Math.min(1.6, Math.sqrt(view.zoom()))
                * Math.max(0.4f, Math.min(1f, cellSize / (26 * density)));

        drawCells(painter, board, state, view);

        for (int i = 0; i + 3 < board.walls.length; i += 4) {
            edge(painter, board.walls, i, view, 3.2f * weight, CONNECTED_EDGE);
        }
        for (int id = 0; id < board.edgeCount(); id++) {
            if (!state.isConnected(id)) {
                openEdge(painter, board.edges, 4 * id, view, 1.7f * weight);
            }
        }
        if (dashCount > 0) {
            painter.segments(dashes, dashCount, 1.7f * weight, OPEN_EDGE);
            dashCount = 0;
        }
        for (int id = 0; id < board.edgeCount(); id++) {
            if (state.isConnected(id)) {
                edge(painter, board.edges, 4 * id, view, 3.2f * weight, CONNECTED_EDGE);
            }
        }
        if (state.lastEdge >= 0 && state.lastEdge < board.edgeCount()) {
            // A white rim keeps it apart from the walls and dashes around it.
            edge(painter, board.edges, 4 * state.lastEdge, view, 8.4f * weight, LAST_EDGE_RIM);
            edge(painter, board.edges, 4 * state.lastEdge, view, 5f * weight, LAST_EDGE);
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
                    owner == 1 ? FILL_PLAYER1 : owner == 2 ? FILL_PLAYER2
                            : board.cellScores[cell] == 0 ? FILL_DEAD : FILL_OPEN);
        }
    }

    private void edge(Painter painter, float[] segments, int at, Viewport view, float width,
                      int color) {
        float x1 = view.screenX(segments[at]);
        float y1 = view.screenY(segments[at + 1]);
        float x2 = view.screenX(segments[at + 2]);
        float y2 = view.screenY(segments[at + 3]);
        if (onScreen(view, x1, y1, x2, y2)) {
            painter.line(x1, y1, x2, y2, width, color);
        }
    }

    /**
     * An open edge as evenly spaced dashes that start and end exactly on its
     * ends; the dashes are collected and drawn together by the caller. An edge
     * too short for two dashes is drawn solid.
     */
    private void openEdge(Painter painter, float[] segments, int at, Viewport view,
                          float width) {
        float x1 = view.screenX(segments[at]);
        float y1 = view.screenY(segments[at + 1]);
        float x2 = view.screenX(segments[at + 2]);
        float y2 = view.screenY(segments[at + 3]);
        if (!onScreen(view, x1, y1, x2, y2)) {
            return;
        }
        float length = (float) Math.hypot(x2 - x1, y2 - y1);
        float wanted = Math.max(3 * width, 4.5f * density);
        float gap = Math.max(2 * width, 3 * density);
        int count = (int) ((length + gap) / (wanted + gap));
        if (count < 2) {
            painter.line(x1, y1, x2, y2, width, OPEN_EDGE);
            return;
        }
        if (4 * (dashCount + count) > dashes.length) {
            dashes = java.util.Arrays.copyOf(dashes, 2 * Math.max(dashes.length, 4 * count));
        }
        float dash = (length - (count - 1) * gap) / count; // at least `wanted`
        float ux = (x2 - x1) / length;
        float uy = (y2 - y1) / length;
        for (int i = 0; i < count; i++) {
            float from = i * (dash + gap);
            float to = from + dash;
            int k = 4 * dashCount++;
            dashes[k] = x1 + ux * from;
            dashes[k + 1] = y1 + uy * from;
            dashes[k + 2] = x1 + ux * to;
            dashes[k + 3] = y1 + uy * to;
        }
    }

    private boolean onScreen(Viewport view, float x1, float y1, float x2, float y2) {
        float reach = 8 * density;
        return !(Math.max(x1, x2) < -reach || Math.max(y1, y2) < -reach
                || Math.min(x1, x2) > view.viewWidth() + reach
                || Math.min(y1, y2) > view.viewHeight() + reach);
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
            if (board.cellScores[cell] == 0) {
                continue; // a dead cell shows no score
            }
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
