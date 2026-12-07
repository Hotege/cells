package io.github.hotege.cells.ui;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;

import io.github.hotege.cells.render.Painter;

/** {@link Painter} on an Android canvas. */
final class CanvasPainter implements Painter {
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private Canvas canvas;

    CanvasPainter() {
        fill.setStyle(Paint.Style.FILL);
        stroke.setStyle(Paint.Style.STROKE);
        label.setTextAlign(Paint.Align.CENTER);
        label.setTypeface(Typeface.DEFAULT_BOLD);
    }

    CanvasPainter on(Canvas target) {
        canvas = target;
        return this;
    }

    @Override
    public void fillPolygon(float[] xy, int count, int color) {
        path.rewind();
        path.moveTo(xy[0], xy[1]);
        for (int i = 1; i < count; i++) {
            path.lineTo(xy[2 * i], xy[2 * i + 1]);
        }
        path.close();
        fill.setColor(color);
        canvas.drawPath(path, fill);
    }

    @Override
    public void line(float x1, float y1, float x2, float y2, float width, int color) {
        stroke.setStrokeCap(Paint.Cap.ROUND);
        stroke.setStrokeWidth(width);
        stroke.setColor(color);
        canvas.drawLine(x1, y1, x2, y2, stroke);
    }

    @Override
    public void marker(float x, float y, float half, int color) {
        fill.setColor(color);
        canvas.drawRect(x - half, y - half, x + half, y + half, fill);
        stroke.setStrokeCap(Paint.Cap.BUTT);
        stroke.setStrokeWidth(1);
        stroke.setColor(0xffffffff);
        canvas.drawRect(x - half, y - half, x + half, y + half, stroke);
    }

    @Override
    public void strokeRect(float left, float top, float right, float bottom, float width,
                           int color) {
        stroke.setStrokeCap(Paint.Cap.BUTT);
        stroke.setStrokeWidth(width);
        stroke.setColor(color);
        canvas.drawRect(left, top, right, bottom, stroke);
    }

    @Override
    public void text(String text, float x, float y, float size, int color) {
        label.setTextSize(size);
        label.setColor(color);
        canvas.drawText(text, x, y - (label.ascent() + label.descent()) / 2, label);
    }
}
