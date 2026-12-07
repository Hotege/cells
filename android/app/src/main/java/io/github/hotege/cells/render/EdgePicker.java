package io.github.hotege.cells.render;

/** Finds the open edge a finger means. */
public final class EdgePicker {
    public static final class Pick {
        public final int edgeId;
        /** Another open edge is almost as close, so the finger may have meant that one. */
        public final boolean ambiguous;

        public Pick(int edgeId, boolean ambiguous) {
            this.edgeId = edgeId;
            this.ambiguous = ambiguous;
        }
    }

    private EdgePicker() {}

    /**
     * The open edge nearest to screen point (x, y), or null when none is within
     * {@code reach} pixels.
     *
     * @param edges     per edge ax, ay, bx, by in world units
     * @param connected per edge non-zero when connected
     * @param margin    a runner-up closer than this to the winner makes the pick ambiguous
     */
    public static Pick pick(float[] edges, byte[] connected, Viewport view, float x, float y,
                            float reach, float margin) {
        int best = -1;
        float bestDistance = Float.MAX_VALUE;
        float secondDistance = Float.MAX_VALUE;
        for (int i = 0; i < connected.length; i++) {
            if (connected[i] != 0) {
                continue;
            }
            float distance = distanceToSegment(x, y,
                    view.screenX(edges[4 * i]), view.screenY(edges[4 * i + 1]),
                    view.screenX(edges[4 * i + 2]), view.screenY(edges[4 * i + 3]));
            if (distance < bestDistance) {
                secondDistance = bestDistance;
                bestDistance = distance;
                best = i;
            } else if (distance < secondDistance) {
                secondDistance = distance;
            }
        }
        if (best < 0 || bestDistance > reach) {
            return null;
        }
        return new Pick(best, secondDistance - bestDistance < margin);
    }

    static float distanceToSegment(float px, float py, float ax, float ay, float bx, float by) {
        float dx = bx - ax;
        float dy = by - ay;
        float length2 = dx * dx + dy * dy;
        float t = length2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / length2 : 0;
        t = Math.max(0, Math.min(1, t));
        return (float) Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
    }
}
