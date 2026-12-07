package io.github.hotege.cells.render;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class EdgePickerTest {
    // Two horizontal edges 40 apart and one that meets the first at its end.
    private static final float[] EDGES = {0, 0, 100, 0, 0, 40, 100, 40, 100, 0, 140, 30};

    private static Viewport identity() {
        Viewport v = new Viewport();
        v.setSizes(200, 200, 200, 200, 0, 1);
        return v;
    }

    private static EdgePicker.Pick pick(byte[] connected, float x, float y) {
        return EdgePicker.pick(EDGES, connected, identity(), x, y, 15, 4);
    }

    @Test
    public void picksTheNearestOpenEdge() {
        EdgePicker.Pick pick = pick(new byte[3], 50, 36);
        assertEquals(1, pick.edgeId);
        assertFalse(pick.ambiguous);
    }

    @Test
    public void skipsConnectedEdgesAndRespectsTheReach() {
        assertNull(pick(new byte[] {0, 1, 0}, 50, 36));
        assertNull(pick(new byte[3], 50, 20));
        assertNull(pick(new byte[] {1, 1, 1}, 50, 0));
    }

    @Test
    public void aTapNearAJointIsAmbiguous() {
        assertTrue(pick(new byte[3], 101, 0).ambiguous);
        assertFalse(pick(new byte[] {0, 0, 1}, 99, 1).ambiguous);
    }

    @Test
    public void distanceUsesTheSegmentNotTheLine() {
        assertEquals(5, EdgePicker.distanceToSegment(-3, 4, 0, 0, 100, 0), 1e-5);
        assertEquals(5, EdgePicker.distanceToSegment(3, 4, 0, 0, 0, 0), 1e-5);
    }
}
