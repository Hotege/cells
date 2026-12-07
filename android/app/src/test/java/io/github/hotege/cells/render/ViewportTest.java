package io.github.hotege.cells.render;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class ViewportTest {
    private static Viewport view() {
        Viewport v = new Viewport();
        v.setSizes(520, 820, 700, 1000, 10, 4);
        return v;
    }

    @Test
    public void theWholeBoardIsCentredAtFirst() {
        Viewport v = view();
        assertEquals(500f / 700, v.scale(), 1e-5);
        assertEquals(10, v.screenX(0), 1e-3);
        assertEquals(510, v.screenX(700), 1e-3);
        assertEquals(410, (v.screenY(0) + v.screenY(1000)) / 2, 1e-3);
    }

    @Test
    public void zoomingKeepsThePointUnderTheFingers() {
        Viewport v = view();
        float worldX = (200 - v.screenX(0)) / v.scale();
        float worldY = (300 - v.screenY(0)) / v.scale();
        v.zoomBy(2, 200, 300);
        assertEquals(200, v.screenX(worldX), 1e-2);
        assertEquals(300, v.screenY(worldY), 1e-2);
    }

    @Test
    public void zoomIsLimited() {
        Viewport v = view();
        v.zoomBy(0.1f, 0, 0);
        assertEquals(1, v.zoom(), 1e-6);
        v.zoomBy(1000, 0, 0);
        assertEquals(4 / (500f / 700), v.zoom(), 1e-3);
        v.zoomBy(Float.NaN, 0, 0);
        v.zoomBy(-1, 0, 0);
        assertEquals(4, v.scale(), 1e-3);
    }

    @Test
    public void theBoardCannotBeDraggedAway() {
        Viewport v = view();
        v.panBy(300, -300); // it fits: stays centred
        assertEquals(10, v.screenX(0), 1e-3);
        v.zoomBy(3, 260, 410);
        v.panBy(1e6f, 1e6f);
        assertEquals(10, v.screenX(0), 1e-2);
        assertEquals(10, v.screenY(0), 1e-2);
        v.panBy(-1e6f, -1e6f);
        assertEquals(510, v.screenX(700), 1e-2);
        assertEquals(810, v.screenY(1000), 1e-2);
        v.reset();
        assertEquals(1, v.zoom(), 1e-6);
    }

    @Test
    public void tinyViewsDoNotBreakIt() {
        Viewport v = new Viewport();
        v.setSizes(1, 1, 700, 1000, 10, 4);
        assertTrue(v.scale() > 0);
    }
}
