package io.github.hotege.cells.render;

/**
 * Turns taps into moves. A clear tap connects the edge at once; an ambiguous one
 * (or every tap, if the user wants that) only marks the edge, and a second tap
 * on the same edge connects it. A wrong edge can give away cells and there is no
 * undo, so in doubt nothing happens.
 */
public final class TapSelector {
    private int pending = -1;
    private boolean alwaysConfirm;

    public void setAlwaysConfirm(boolean confirm) {
        alwaysConfirm = confirm;
        clear();
    }

    /** The edge waiting for its second tap, or -1. */
    public int pending() {
        return pending;
    }

    public void clear() {
        pending = -1;
    }

    /** The edge to connect now, or -1. {@code pick} is null for a tap on nothing. */
    public int tap(EdgePicker.Pick pick) {
        if (pick == null) {
            pending = -1;
            return -1;
        }
        if (pick.edgeId != pending && (alwaysConfirm || pick.ambiguous)) {
            pending = pick.edgeId;
            return -1;
        }
        pending = -1;
        return pick.edgeId;
    }
}
