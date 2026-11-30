// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

/**
 * sonicmania-mobile: what fills the screen around the logos, intro video and title screen (portrait), drawn
 * in code (no game art): 0 = sky and sea, 1 = menu yellow with rings, 2 = title card bands.
 */
final class IntroBackdrop extends Drawable {
    static final int SKY_AND_SEA = 0, MENU_YELLOW = 1, TITLE_BANDS = 2;
    static final String[] NAMES = { "Sky and sea", "Menu yellow", "Title card bands" };

    private static final int YELLOW = Color.rgb(240, 200, 0);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private int style;

    IntroBackdrop(int style) {
        this.style = style;
        ring.setStyle(Paint.Style.STROKE);
    }

    // black first, then fades in to the pattern (with the logos / intro video). Frame callbacks drive the
    // redraws, timed by the clock: invalidating from draw() alone stalled part way (the bars stayed grey), and
    // an animator is skipped when the phone's animations are reduced or off.
    private static final long FADE_DELAY_MS = 2000, FADE_MS = 1500;
    private float shown = 1f; // 0 = black, 1 = the pattern
    private long fadeStart;
    private final android.view.Choreographer.FrameCallback fadeFrame = new android.view.Choreographer.FrameCallback() {
        @Override
        public void doFrame(long frameTimeNanos) {
            long t = android.os.SystemClock.uptimeMillis() - fadeStart - FADE_DELAY_MS;
            shown  = t <= 0 ? 0f : Math.min(1f, t / (float) FADE_MS);
            invalidateSelf();
            if (shown < 1f)
                android.view.Choreographer.getInstance().postFrameCallback(this);
        }
    };

    /** black until startFade() (app start: the logos have not begun yet) */
    void holdBlack() {
        android.view.Choreographer.getInstance().removeFrameCallback(fadeFrame);
        shown = 0f;
        invalidateSelf();
    }

    void startFade() {
        android.view.Choreographer.getInstance().removeFrameCallback(fadeFrame);
        fadeStart = android.os.SystemClock.uptimeMillis();
        shown     = 0f;
        invalidateSelf();
        android.view.Choreographer.getInstance().postFrameCallback(fadeFrame);
    }

    void setStyle(int style) {
        if (this.style != style) {
            this.style = style;
            invalidateSelf();
        }
    }

    @Override
    public void draw(Canvas c) {
        Rect b = getBounds();
        float w = b.width(), h = b.height();
        fill.setShader(null);
        fill.setColor(Color.BLACK); // opaque: the fade overlay below leaves the paint see-through otherwise
        switch (style) {
            case MENU_YELLOW: drawMenu(c, b, w, h); break;
            case TITLE_BANDS: drawBands(c, b, w, h); break;
            default: drawSky(c, b, w, h); break;
        }
        if (shown < 1f) {
            fill.setShader(null);
            fill.setColor(Color.argb((int) (255 * (1f - shown)), 0, 0, 0));
            c.drawRect(b, fill);
        }
    }

    // sky above (deep blue to the light sky of the title picture), sea below (ocean blue to navy)
    private void drawSky(Canvas c, Rect b, float w, float h) {
        float mid = b.top + h / 2;
        fill.setShader(new LinearGradient(0, b.top, 0, mid, Color.rgb(16, 40, 150), Color.rgb(120, 196, 244), Shader.TileMode.CLAMP));
        c.drawRect(b.left, b.top, b.right, mid, fill);
        fill.setShader(new LinearGradient(0, mid, 0, b.bottom, Color.rgb(24, 96, 216), Color.rgb(8, 24, 90), Shader.TileMode.CLAMP));
        c.drawRect(b.left, mid, b.right, b.bottom, fill);
        fill.setShader(null);
    }

    // the menu background: yellow with thin grey and orange rings, a dot on each
    private void drawMenu(Canvas c, Rect b, float w, float h) {
        c.drawColor(YELLOW);
        float s = Math.min(w, h);
        ring.setStrokeWidth(s * 0.018f);
        ringAt(c, b.left + w * 0.45f, b.top + h * 0.17f, s * 0.55f, Color.rgb(150, 166, 184), 0.85f);
        ringAt(c, b.left + w * 0.28f, b.top + h * 0.12f, s * 0.17f, Color.rgb(240, 144, 32), 0.3f);
        ringAt(c, b.left + w * 0.55f, b.top + h * 0.86f, s * 0.52f, Color.rgb(150, 166, 184), 0.1f);
        ringAt(c, b.left + w * 0.86f, b.top + h * 0.93f, s * 0.2f, Color.rgb(240, 144, 32), 0.6f);
    }

    private void ringAt(Canvas c, float x, float y, float r, int color, float dotTurn) {
        ring.setColor(color);
        c.drawCircle(x, y, r, ring);
        double a = dotTurn * Math.PI * 2;
        fill.setColor(color);
        c.drawCircle(x + (float) Math.cos(a) * r, y + (float) Math.sin(a) * r, ring.getStrokeWidth() * 2.4f, fill);
    }

    // the zone title cards: diagonal orange, blue, red and teal bands over yellow, repeating
    private void drawBands(Canvas c, Rect b, float w, float h) {
        c.drawColor(YELLOW);
        int[] colors = { Color.rgb(240, 144, 32), Color.rgb(64, 96, 176), Color.rgb(240, 80, 48), Color.rgb(96, 192, 160) };
        float[] offs = { 0f, 0.42f, 0.66f, 0.88f }, widths = { 0.34f, 0.18f, 0.14f, 0.07f };
        float period = w * 1.3f, slope = 0.8f;
        int from = (int) Math.floor(-(h * slope) / period) - 1, to = (int) Math.ceil(w / period) + 1;
        for (int k = from; k <= to; ++k) {
            for (int i = 0; i < colors.length; ++i) {
                float x0 = b.left + k * period + offs[i] * period, x1 = x0 + widths[i] * period;
                path.reset();
                path.moveTo(x0, b.top);
                path.lineTo(x1, b.top);
                path.lineTo(x1 + h * slope, b.bottom);
                path.lineTo(x0 + h * slope, b.bottom);
                path.close();
                fill.setColor(colors[i]);
                c.drawPath(path, fill);
            }
        }
    }

    @Override public void setAlpha(int alpha) {}
    @Override public void setColorFilter(ColorFilter cf) {}
    @Override public int getOpacity() { return PixelFormat.OPAQUE; }
}
