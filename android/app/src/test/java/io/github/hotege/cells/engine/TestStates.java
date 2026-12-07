package io.github.hotege.cells.engine;

/** Builds game snapshots for tests that run without the native library. */
public final class TestStates {
    private TestStates() {}

    public static GameState of(byte[] edgeConnected, byte[] cellOwners, int... recentEdges) {
        return new GameState(new int[] {1, 0, 0, edgeConnected.length, 0, 0, -1, 0, 0},
                edgeConnected, cellOwners, recentEdges);
    }
}
