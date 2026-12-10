package io.github.hotege.cells.engine;

/** The unchanging geometry of a board, in world units. The arrays must not be modified. */
public final class BoardData {
    public final float width;
    public final float height;
    public final int sites;
    public final int removedTriangles;
    private final int totalScore;
    /** Per edge: ax, ay, bx, by. The index of an edge is its id. */
    public final float[] edges;
    /** x, y of every cell polygon vertex, cell after cell. */
    public final float[] polygonPoints;
    /** cellCount() + 1 entries: the first vertex of each cell in polygonPoints. */
    public final int[] cellOffsets;
    /** Per cell: x, y of the centroid. */
    public final float[] cellLabels;
    public final int[] cellScores;
    /** Per cell: 1 for a dead cell (closed from the start, worth 0), else 0. */
    public final byte[] cellDead;
    /** Collapsed degenerate edges, drawn like connected ones. Per segment: ax, ay, bx, by. */
    public final float[] walls;
    /** The Poisson radius, a measure of the size of a cell. */
    public final float radius;

    public BoardData(float width, float height, float radius, int sites, int removedTriangles,
                     int totalScore, float[] edges, float[] polygonPoints, int[] cellOffsets, float[] cellLabels,
                     int[] cellScores, byte[] cellDead, float[] walls) {
        this.width = width;
        this.height = height;
        this.radius = radius;
        this.sites = sites;
        this.removedTriangles = removedTriangles;
        this.totalScore = totalScore;
        this.edges = edges;
        this.polygonPoints = polygonPoints;
        this.cellOffsets = cellOffsets;
        this.cellLabels = cellLabels;
        this.cellScores = cellScores;
        this.cellDead = cellDead;
        this.walls = walls;
    }

    public int edgeCount() {
        return edges.length / 4;
    }

    /** Whether the cell is dead: closed from the start and nobody can claim it. */
    public boolean isDead(int cell) {
        return cellDead[cell] != 0;
    }

    public int cellCount() {
        return cellScores.length;
    }

    /** Every point that can be won on this board, as counted by the library. */
    public int totalScore() {
        return totalScore;
    }
}
