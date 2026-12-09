package io.github.hotege.cells.render;

/** What {@link BoardRenderer} draws with. Coordinates in pixels, colours as 0xAARRGGBB. */
public interface Painter {
    /** Fills the polygon of the first {@code count} points of {@code xy}. */
    void fillPolygon(float[] xy, int count, int color);

    /** A line with round ends. */
    void line(float x1, float y1, float x2, float y2, float width, int color);

    /**
     * The first {@code count} separate segments of {@code xy}, four numbers each
     * (x1, y1, x2, y2), with flat ends so that gaps between them stay visible.
     */
    void segments(float[] xy, int count, float width, int color);

    void strokeRect(float left, float top, float right, float bottom, float width, int color);

    /** Text centred on (x, y) in both directions. */
    void text(String text, float x, float y, float size, int color);
}
