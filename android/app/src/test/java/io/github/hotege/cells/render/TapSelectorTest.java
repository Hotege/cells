package io.github.hotege.cells.render;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class TapSelectorTest {
    private static EdgePicker.Pick clear(int edge) {
        return new EdgePicker.Pick(edge, false);
    }

    private static EdgePicker.Pick unclear(int edge) {
        return new EdgePicker.Pick(edge, true);
    }

    @Test
    public void aClearTapPlaysAtOnce() {
        TapSelector selector = new TapSelector();
        assertEquals(3, selector.tap(clear(3)));
        assertEquals(-1, selector.pending());
    }

    @Test
    public void anUnclearTapNeedsASecondOneOnTheSameEdge() {
        TapSelector selector = new TapSelector();
        assertEquals(-1, selector.tap(unclear(3)));
        assertEquals(3, selector.pending());
        assertEquals(-1, selector.tap(unclear(4))); // the other candidate: move the mark
        assertEquals(4, selector.pending());
        assertEquals(4, selector.tap(unclear(4)));
        assertEquals(-1, selector.pending());
    }

    @Test
    public void aTapOnNothingForgetsTheMark() {
        TapSelector selector = new TapSelector();
        selector.tap(unclear(3));
        assertEquals(-1, selector.tap(null));
        assertEquals(-1, selector.pending());
    }

    @Test
    public void everyMoveCanBeMadeToNeedConfirmation() {
        TapSelector selector = new TapSelector();
        selector.setAlwaysConfirm(true);
        assertEquals(-1, selector.tap(clear(3)));
        assertEquals(3, selector.tap(clear(3)));
    }
}
