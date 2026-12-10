package io.github.hotege.cells.engine;

/** The functions of app/src/main/cpp/jni_bridge.cpp. Use {@link GameSession} instead. */
final class Native {
    static {
        System.loadLibrary("cells_android");
    }

    private Native() {}

    static native long create(double width, double height, double radius, int attempts,
                              int maxScore, long seed, long opponentSeed, Runnable ready);

    static native void destroy(long handle);

    static native double[] boardInfo(long handle);

    static native float[] edges(long handle);

    static native float[] polygonPoints(long handle);

    static native int[] cellOffsets(long handle);

    static native float[] cellLabels(long handle);

    static native int[] cellScores(long handle);

    static native byte[] cellDead(long handle);

    static native float[] walls(long handle);

    static native int[] state(long handle);

    static native byte[] edgeConnected(long handle);

    static native byte[] cellOwners(long handle);

    static native int lastEdge(long handle);

    static native int[] history(long handle);

    static native boolean replay(long handle, int[] edges);

    static native int[] play(long handle, int edgeId);

    static native void configure(long handle, boolean seat1, boolean seat2, int level,
                                 double thinkSeconds, int threads, int minMoveMillis);

    static native void resume(long handle);

    static native void stop(long handle);

    static native double[] update(long handle);

    static native byte[] svg(long handle);
}
