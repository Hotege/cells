package io.github.hotege.cells.render;

/**
 * Where the board is on the screen: fitted into the view at zoom 1, and from
 * there magnified and moved by the user without ever losing the board.
 */
public final class Viewport {
    private float viewWidth;
    private float viewHeight;
    private float boardWidth = 1;
    private float boardHeight = 1;
    private float padding;
    private float maxZoom = 1;
    private float fit = 1;
    private float zoom = 1;
    private float offsetX;
    private float offsetY;

    /**
     * Sets the sizes and shows the whole board.
     *
     * @param maxScale largest number of pixels per world unit the user can zoom
     *                 to; at least four times the fitted size is always allowed
     */
    public void setSizes(float viewW, float viewH, float boardW, float boardH, float pad,
                         float maxScale) {
        viewWidth = viewW;
        viewHeight = viewH;
        boardWidth = Math.max(1e-3f, boardW);
        boardHeight = Math.max(1e-3f, boardH);
        padding = pad;
        float availableW = Math.max(1, viewW - 2 * pad);
        float availableH = Math.max(1, viewH - 2 * pad);
        fit = Math.min(availableW / boardWidth, availableH / boardHeight);
        maxZoom = Math.max(4, maxScale / fit);
        reset();
    }

    public void reset() {
        zoom = 1;
        offsetX = 0;
        offsetY = 0;
        clamp();
    }

    /** Pixels per world unit. */
    public float scale() {
        return fit * zoom;
    }

    public float zoom() {
        return zoom;
    }

    public float viewWidth() {
        return viewWidth;
    }

    public float viewHeight() {
        return viewHeight;
    }

    public float screenX(float worldX) {
        return offsetX + worldX * scale();
    }

    public float screenY(float worldY) {
        return offsetY + worldY * scale();
    }

    /** Magnifies by {@code factor}, keeping the board point under (x, y) in place. */
    public void zoomBy(float factor, float x, float y) {
        if (!(factor > 0) || Float.isInfinite(factor)) {
            return;
        }
        float before = scale();
        zoom = Math.max(1, Math.min(maxZoom, zoom * factor));
        float ratio = scale() / before;
        offsetX = x - (x - offsetX) * ratio;
        offsetY = y - (y - offsetY) * ratio;
        clamp();
    }

    public void panBy(float dx, float dy) {
        offsetX += dx;
        offsetY += dy;
        clamp();
    }

    private void clamp() {
        offsetX = clampAxis(offsetX, boardWidth * scale(), viewWidth);
        offsetY = clampAxis(offsetY, boardHeight * scale(), viewHeight);
    }

    // A board narrower than the view stays centred; a wider one covers it.
    private float clampAxis(float offset, float drawn, float view) {
        if (drawn <= view - 2 * padding + 0.5f) {
            return (view - drawn) * 0.5f;
        }
        return Math.max(view - padding - drawn, Math.min(padding, offset));
    }
}
