package io.github.hotege.cells.render;

/** What {@link BoardRenderer} draws with. Coordinates in pixels, colours as 0xAARRGGBB. */
public interface Painter {
    /** Fills the polygon of the first {@code count} points of {@code xy}. */
    void fillPolygon(float[] xy, int count, int color);

    /** A line with round ends. */
    void line(float x1, float y1, float x2, float y2, float width, int color);

    /** A filled square with a thin white outline, centred on (x, y). */
    void marker(float x, float y, float half, int color);

    void strokeRect(float left, float top, float right, float bottom, float width, int color);

    /** Text centred on (x, y) in both directions. */
    void text(String text, float x, float y, float size, int color);
}
