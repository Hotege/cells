package io.github.hotege.cells.ui;

import android.content.Context;
import android.graphics.Canvas;
import android.util.AttributeSet;
import android.view.GestureDetector;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;

import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.GameState;
import io.github.hotege.cells.render.BoardRenderer;
import io.github.hotege.cells.render.EdgePicker;
import io.github.hotege.cells.render.TapSelector;
import io.github.hotege.cells.render.Viewport;

/** The board: tap an edge to connect it, pinch to zoom, drag to move. */
public final class BoardView extends View {
    public interface Listener {
        void onEdgeChosen(int edgeId);

        /** An edge was marked for confirmation, or the mark went away. */
        void onPendingEdgeChanged();
    }

    private static final float REACH_DP = 24;
    private static final float AMBIGUITY_DP = 5;
    private static final float PADDING_DP = 8;
    /** Largest zoom: a Poisson radius may grow to this many dp. */
    private static final float ZOOMED_RADIUS_DP = 90;

    private final float density;
    private final Viewport viewport = new Viewport();
    private final TapSelector selector = new TapSelector();
    private final BoardRenderer renderer;
    private final CanvasPainter painter = new CanvasPainter();
    private final GestureDetector gestures;
    private final ScaleGestureDetector scales;
    private Listener listener;
    private BoardData board;
    private GameState state;
    private int pressed = -1;

    public BoardView(Context context, AttributeSet attributes) {
        super(context, attributes);
        density = getResources().getDisplayMetrics().density;
        renderer = new BoardRenderer(density);
        gestures = new GestureDetector(context, new Gestures());
        gestures.setIsLongpressEnabled(false); // a slow tap is still a tap
        scales = new ScaleGestureDetector(context, new Pinch());
        scales.setQuickScaleEnabled(false); // would swallow quick successive taps
    }

    void setListener(Listener listener) {
        this.listener = listener;
    }

    void setAlwaysConfirm(boolean confirm) {
        selector.setAlwaysConfirm(confirm);
        invalidate();
    }

    int pendingEdge() {
        return selector.pending();
    }

    void show(BoardData nextBoard, GameState nextState) {
        boolean replaced = nextBoard != board;
        board = nextBoard;
        state = nextState;
        int pending = selector.pending();
        if (replaced) {
            selector.clear();
            pressed = -1;
            fit();
        } else if (pending >= 0 && (!state.acceptsInput() || state.isConnected(pending))) {
            selector.clear();
        }
        invalidate();
    }

    void resetView() {
        viewport.reset();
        invalidate();
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        super.onSizeChanged(width, height, oldWidth, oldHeight);
        fit();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (board != null) {
            renderer.draw(painter.on(canvas), board, state, viewport,
                    pressed >= 0 ? pressed : selector.pending());
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        scales.onTouchEvent(event);
        gestures.onTouchEvent(event);
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL
                || action == MotionEvent.ACTION_POINTER_DOWN) {
            press(-1);
        }
        return true;
    }

    @Override
    public boolean performClick() {
        return super.performClick();
    }

    private void fit() {
        if (board != null && getWidth() > 0 && getHeight() > 0) {
            viewport.setSizes(getWidth(), getHeight(), board.width, board.height,
                    PADDING_DP * density, ZOOMED_RADIUS_DP * density / board.radius);
        }
    }

    private EdgePicker.Pick pickAt(float x, float y) {
        if (board == null || !state.acceptsInput()) {
            return null;
        }
        return EdgePicker.pick(board.edges, state.edgeConnected, viewport, x, y,
                REACH_DP * density, AMBIGUITY_DP * density);
    }

    private void press(int edgeId) {
        if (pressed != edgeId) {
            pressed = edgeId;
            invalidate();
        }
    }

    private final class Gestures extends GestureDetector.SimpleOnGestureListener {
        @Override
        public boolean onDown(MotionEvent event) {
            EdgePicker.Pick pick = pickAt(event.getX(), event.getY());
            press(pick == null ? -1 : pick.edgeId);
            return true;
        }

        @Override
        public boolean onSingleTapUp(MotionEvent event) {
            performClick();
            if (board == null || !state.acceptsInput()) {
                return true;
            }
            int edge = selector.tap(pickAt(event.getX(), event.getY()));
            pressed = -1;
            invalidate();
            if (listener != null) {
                if (edge >= 0) {
                    listener.onEdgeChosen(edge);
                } else {
                    listener.onPendingEdgeChanged();
                }
            }
            return true;
        }

        @Override
        public boolean onScroll(MotionEvent first, MotionEvent current, float dx, float dy) {
            press(-1);
            if (!scales.isInProgress()) {
                viewport.panBy(-dx, -dy);
                invalidate();
            }
            return true;
        }
    }

    private final class Pinch extends ScaleGestureDetector.SimpleOnScaleGestureListener {
        private float focusX;
        private float focusY;

        @Override
        public boolean onScaleBegin(ScaleGestureDetector detector) {
            focusX = detector.getFocusX();
            focusY = detector.getFocusY();
            press(-1);
            return true;
        }

        @Override
        public boolean onScale(ScaleGestureDetector detector) {
            float x = detector.getFocusX();
            float y = detector.getFocusY();
            viewport.zoomBy(detector.getScaleFactor(), x, y);
            viewport.panBy(x - focusX, y - focusY);
            focusX = x;
            focusY = y;
            invalidate();
            return true;
        }
    }
}
