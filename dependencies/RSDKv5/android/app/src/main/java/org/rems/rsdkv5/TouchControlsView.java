// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.Log;
import android.util.SparseArray;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

import org.json.JSONObject;

import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/**
 * sonicmania-mobile: on-screen gamepad. Layout comes from assets/controls_layout.json
 * (shared with the web build, see controls/layout.json). Pressed buttons are sent to the
 * engine as a bitmask via RSDK.nativeSetTouchPad -> InputDeviceTouchPad.
 */
public class TouchControlsView extends View {
    // must match TouchPadButtons in PDBInputDevice.hpp
    static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, A = 16, B = 32, X = 64, Y = 128, START = 256, SELECT = 512;

    private static final int CTRL_NONE = 0, CTRL_DPAD = 1, CTRL_BUTTONS = 2;

    private final boolean overlay;
    private final Runnable openSettings;
    private JSONObject cfg;
    private boolean haptics = true;
    private float gearX, gearY, gearR;
    private static final int GEAR = 1 << 30; // UI-only pseudo button, never sent to the engine
    private static final int FF = 1 << 29;   // UI-only: fast-forward while held
    private static final int MAPBTN = 1 << 28; // UI-only: opens the level map overlay
    private static final int ZOOMBTN = 1 << 27; // UI-only: cycles the zoom level
    private static final int POCKET = 1 << 26; // UI-only: the shield in the pocket (shown while there is one)
    private static final int UI_BITS = GEAR | FF | MAPBTN | ZOOMBTN | POCKET;
    private static final int[] SHIELDS = { 0, Color.rgb(90, 140, 230), Color.rgb(110, 210, 230), Color.rgb(240, 120, 50), Color.rgb(240, 215, 80) };
    private float pocketX, pocketY, pocketR;
    private int pocket = 0; // blue, bubble, fire, lightning
    private final Runnable pocketPoll = new Runnable() {
        @Override public void run() {
            int held = 0;
            try { held = RSDK.nativePocketHeld(); } catch (Throwable ignored) {}
            if (held < 0 || held >= SHIELDS.length) held = 0;
            if (held != pocket) { pocket = held; invalidate(); }
            postDelayed(this, 100);
        }
    };
    private float zoomX, zoomY, zoomR;
    private int zoomLevel = 0;
    private Runnable cycleZoom;

    /** zoom button under the settings gear: shows the level (0-2 dots), a tap cycles it */
    public void setZoom(int level, Runnable cycle) {
        zoomLevel = level;
        cycleZoom = cycle;
        invalidate();
    }
    private float mapX, mapY, mapR;
    private Runnable openMap;

    public void setOpenMap(Runnable r) { openMap = r; }

    // map: inside a level (not the continue screen, special/bonus stages), or every act's map from the landscape menus
    private boolean mapEnabled = false;
    private final Runnable mapPoll = new Runnable() {
        @Override public void run() {
            boolean a = false;
            try { a = RSDK.nativeMapAvailable() || (overlay && RSDK.nativeMenuTouch()); } catch (Throwable ignored) {} // landscape menus: the level maps (#9)
            if (a != mapEnabled) { mapEnabled = a; invalidate(); }
            postDelayed(this, 400);
        }
    };
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); post(mapPoll); post(pocketPoll); }
    @Override protected void onDetachedFromWindow() { removeCallbacks(mapPoll); removeCallbacks(pocketPoll); super.onDetachedFromWindow(); }
    private float ffX, ffY, ffR;
    private boolean ffOn = false;
    private int ffSpeed = 3;

    // resolved geometry in px
    private float dpadX, dpadY, dpadR, dpadDead;
    private float abxyX, abxyY, abxySpread, btnR;
    private final RectF startRect = new RectF(), selectRect = new RectF();
    private boolean hasSelect; // SELECT only when the layout lists it
    private float opacity = 1f;

    // per pointer: which control captured it and what it currently presses
    private final SparseArray<int[]> pointers = new SparseArray<>();
    private int mask = 0;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();

    public TouchControlsView(Context ctx, boolean overlay, Runnable openSettings) {
        super(ctx);
        this.overlay = overlay;
        this.openSettings = openSettings;
        try (InputStream in = ctx.getAssets().open("controls_layout.json")) {
            byte[] buf = new byte[in.available()];
            int n = in.read(buf);
            cfg = new JSONObject(new String(buf, 0, n, StandardCharsets.UTF_8)).getJSONObject(overlay ? "landscape" : "portrait");
        } catch (Exception e) {
            Log.e("RSDKv5-J", "controls layout load failed", e);
            cfg = new JSONObject();
        }
        stroke.setStyle(Paint.Style.STROKE);
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.DEFAULT_BOLD);
        setHapticFeedbackEnabled(true);
        reloadPrefs();
        if (!overlay)
            setBackgroundColor(Color.rgb(18, 18, 24));
    }

    private float f(String obj, String key, float def) {
        JSONObject o = cfg.optJSONObject(obj);
        return o == null ? def : (float) o.optDouble(key, def);
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        float u = Math.min(w, h);
        dpadX = f("dpad", "x", 0.25f) * w;
        dpadY = f("dpad", "y", 0.6f) * h;
        dpadR = f("dpad", "r", 0.2f) * u;
        dpadDead = f("dpad", "deadzone", 0.22f) * dpadR;
        abxyX = f("abxy", "x", 0.75f) * w;
        abxyY = f("abxy", "y", 0.6f) * h;
        abxySpread = f("abxy", "spread", 0.115f) * u;
        btnR = f("abxy", "r", 0.075f) * u;
        hasSelect = cfg.has("select");
        setRect(selectRect, "select", w, h, u);
        setRect(startRect, "start", w, h, u);
        opacity = overlay ? Prefs.overlayOpacity(getContext()) / 100f : (float) cfg.optDouble("opacity", 1.0);
        gearX = f("settings", "x", 0.07f) * w;
        gearY = f("settings", "y", 0.08f) * h;
        gearR = f("settings", "r", 0.045f) * u;
        ffX = f("ff", "x", 0.93f) * w;
        ffY = f("ff", "y", 0.08f) * h;
        ffR = f("ff", "r", 0.045f) * u;
        mapX = f("map", "x", 0.19f) * w;
        mapY = f("map", "y", 0.08f) * h;
        mapR = f("map", "r", 0.045f) * u;
        zoomX = f("zoom", "x", overlay ? 0.145f : 0.07f) * w;
        zoomY = f("zoom", "y", overlay ? 0.08f : 0.2f) * h;
        zoomR = f("zoom", "r", 0.045f) * u;
        pocketX = f("pocket", "x", overlay ? 0.87f : 0.75f) * w;
        pocketY = f("pocket", "y", overlay ? 0.3f : 0.27f) * h;
        pocketR = f("pocket", "r", 0.06f) * u;
        stroke.setStrokeWidth(u * 0.006f);
    }

    private void setRect(RectF r, String name, int w, int h, float u) {
        float cx = f(name, "x", 0.5f) * w, cy = f(name, "y", 0.1f) * h;
        float hw = f(name, "w", 0.15f) * u / 2, hh = f(name, "h", 0.05f) * u / 2;
        r.set(cx - hw, cy - hh, cx + hw, cy + hh);
    }

    // ---- hit testing -------------------------------------------------------------------------

    private int dpadMask(float x, float y) {
        float dx = x - dpadX, dy = y - dpadY;
        if (dx * dx + dy * dy < dpadDead * dpadDead)
            return 0;
        double ang = Math.toDegrees(Math.atan2(-dy, dx)); // 0 = right, 90 = up
        if (ang < 0) ang += 360;
        int sector = (int) Math.floor(((ang + 22.5) % 360) / 45); // 8-way
        switch (sector) {
            case 0: return RIGHT;
            case 1: return RIGHT | UP;
            case 2: return UP;
            case 3: return UP | LEFT;
            case 4: return LEFT;
            case 5: return LEFT | DOWN;
            case 6: return DOWN;
            default: return DOWN | RIGHT;
        }
    }

    private float[] buttonPos(int bit) {
        switch (bit) {
            case A: return new float[] { abxyX, abxyY + abxySpread };
            case B: return new float[] { abxyX + abxySpread, abxyY };
            case X: return new float[] { abxyX - abxySpread, abxyY };
            default: return new float[] { abxyX, abxyY - abxySpread }; // Y
        }
    }

    private int buttonsMask(float x, float y) {
        // nearest face button, generous radius so thumbs between two buttons still hit one
        int best = 0;
        float bestD = btnR * 1.45f;
        for (int bit : new int[] { A, B, X, Y }) {
            float[] p = buttonPos(bit);
            float d = (float) Math.hypot(x - p[0], y - p[1]);
            if (d < bestD) { bestD = d; best = bit; }
        }
        return best;
    }

    private boolean inRect(RectF r, float x, float y) {
        float pad = r.height() * 0.6f;
        return x >= r.left - pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad;
    }

    public void reloadPrefs() {
        haptics = Prefs.haptics(getContext());
        ffSpeed = Prefs.ffSpeed(getContext());
        if (getWidth() > 0)
            onSizeChanged(getWidth(), getHeight(), 0, 0);
        invalidate();
    }

    // sonicmania-mobile (#37): fingers that went to the game screen instead of the controls (landscape menus)
    private final android.util.SparseBooleanArray gameFingers = new android.util.SparseBooleanArray();

    private static boolean menuTouch() {
        try { return RSDK.nativeMenuTouch(); } catch (UnsatisfiedLinkError ignored) { return false; }
    }

    /** The overlay covers the game surface exactly (landscape), so its coordinates are the surface's. */
    private void toGame(MotionEvent e, int i, int action) {
        float x = e.getX(i) / Math.max(1, getWidth()), y = e.getY(i) / Math.max(1, getHeight());
        RSDK.nativeOnTouch(e.getPointerId(i), action, x, y);
    }

    /** Returns {control, mask} for a new touch. */
    private int[] capture(float x, float y) {
        if (Math.hypot(x - gearX, y - gearY) < gearR * 1.6f)
            return new int[] { CTRL_NONE, GEAR };
        if (Math.hypot(x - ffX, y - ffY) < ffR * 1.6f)
            return new int[] { CTRL_NONE, FF };
        if (Math.hypot(x - mapX, y - mapY) < mapR * 1.6f)
            return new int[] { CTRL_NONE, mapEnabled ? MAPBTN : 0 };
        if (pocket != 0 && Math.hypot(x - pocketX, y - pocketY) < pocketR * 1.4f)
            return new int[] { CTRL_NONE, POCKET };
        if (cycleZoom != null && Math.hypot(x - zoomX, y - zoomY) < zoomR * 1.6f)
            return new int[] { CTRL_NONE, ZOOMBTN };
        if (Math.hypot(x - dpadX, y - dpadY) < dpadR * 1.35f)
            return new int[] { CTRL_DPAD, dpadMask(x, y) };
        if (inRect(startRect, x, y)) return new int[] { CTRL_NONE, START };
        if (hasSelect && inRect(selectRect, x, y)) return new int[] { CTRL_NONE, SELECT };
        if (Math.hypot(x - abxyX, y - abxyY) < abxySpread + btnR * 1.6f)
            return new int[] { CTRL_BUTTONS, buttonsMask(x, y) };
        // loose fallback: left half steers, right half jumps
        if (!overlay && x < getWidth() / 2f) return new int[] { CTRL_DPAD, dpadMask(x, y) };
        if (!overlay) return new int[] { CTRL_BUTTONS, A };
        return new int[] { CTRL_NONE, 0 };
    }

    private void update(int[] p, float x, float y) {
        if (p[0] == CTRL_DPAD) p[1] = dpadMask(x, y);
        else if (p[0] == CTRL_BUTTONS) {
            int m = buttonsMask(x, y);
            if (m != 0) p[1] = m; // slide between face buttons, keep last when drifting off
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        int idx = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int[] p = capture(e.getX(idx), e.getY(idx));
                if (overlay && p[0] == CTRL_NONE && p[1] == 0 && menuTouch()) {
                    // sonicmania-mobile (#37): in the menus a tap off the controls is a tap on the game screen
                    gameFingers.put(e.getPointerId(idx), true);
                    toGame(e, idx, MotionEvent.ACTION_DOWN);
                    return true;
                }
                pointers.put(e.getPointerId(idx), p);
                if (p[1] == POCKET) { // on the press: it is needed in the middle of a jump
                    try { RSDK.nativeUsePocket(); } catch (Throwable ignored) {}
                }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    if (gameFingers.get(e.getPointerId(i))) {
                        toGame(e, i, MotionEvent.ACTION_MOVE);
                        continue;
                    }
                    int[] p = pointers.get(e.getPointerId(i));
                    if (p != null) update(p, e.getX(i), e.getY(i));
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                if (gameFingers.get(e.getPointerId(idx))) {
                    gameFingers.delete(e.getPointerId(idx));
                    toGame(e, idx, MotionEvent.ACTION_UP);
                    return true;
                }
                int[] p = pointers.get(e.getPointerId(idx));
                pointers.remove(e.getPointerId(idx));
                if (p != null && p[1] == GEAR && openSettings != null)
                    openSettings.run();
                if (p != null && p[1] == MAPBTN && openMap != null && mapEnabled)
                    openMap.run();
                if (p != null && p[1] == ZOOMBTN && cycleZoom != null)
                    cycleZoom.run();

                break;
            }
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < gameFingers.size(); i++)
                    RSDK.nativeOnTouch(gameFingers.keyAt(i), MotionEvent.ACTION_UP, 0, 0);
                gameFingers.clear();
                pointers.clear();
                break;
        }
        int newMask = 0;
        for (int i = 0; i < pointers.size(); i++) newMask |= pointers.valueAt(i)[1];
        if (newMask != mask) {
            if (haptics && (newMask & ~mask) != 0)
                performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            mask = newMask;
            RSDK.nativeSetTouchPad(mask & ~UI_BITS);
            boolean ff = (mask & FF) != 0;
            if (ff != ffOn) {
                ffOn = ff;
                RSDK.nativeSetGameSpeed(ffOn ? ffSpeed : 1);
            }
            invalidate();
        }
        return true;
    }

    public void release() {
        pointers.clear();
        mask = 0;
        RSDK.nativeSetTouchPad(0);
        if (ffOn) {
            ffOn = false;
            RSDK.nativeSetGameSpeed(1);
        }
        invalidate();
    }

    // ---- drawing -----------------------------------------------------------------------------

    private int col(int rgb, float a) {
        return Color.argb((int) (255 * a * opacity), Color.red(rgb), Color.green(rgb), Color.blue(rgb));
    }

    @Override
    protected void onDraw(Canvas c) {
        int base = Color.rgb(70, 72, 90), lit = Color.rgb(140, 150, 230), edge = Color.rgb(200, 200, 220);

        // d-pad: rounded cross, each arm lit separately
        float arm = dpadR * 0.36f;
        fill.setColor(col(Color.rgb(40, 42, 55), 0.9f));
        c.drawCircle(dpadX, dpadY, dpadR * 1.08f, fill);
        int[][] arms = { { UP, 0, -1 }, { DOWN, 0, 1 }, { LEFT, -1, 0 }, { RIGHT, 1, 0 } };
        for (int[] a : arms) {
            boolean on = (mask & a[0]) != 0;
            fill.setColor(col(on ? lit : base, 1f));
            float cx = dpadX + a[1] * dpadR * 0.55f, cy = dpadY + a[2] * dpadR * 0.55f;
            float hw = a[1] != 0 ? dpadR * 0.47f : arm, hh = a[2] != 0 ? dpadR * 0.47f : arm;
            c.drawRoundRect(cx - hw, cy - hh, cx + hw, cy + hh, arm * 0.35f, arm * 0.35f, fill);
            // arrow
            fill.setColor(col(edge, 0.8f));
            float tx = dpadX + a[1] * dpadR * 0.72f, ty = dpadY + a[2] * dpadR * 0.72f, s = arm * 0.45f;
            path.reset();
            path.moveTo(tx + a[1] * s, ty + a[2] * s);
            path.lineTo(tx - a[1] * s * 0.6f + a[2] * s, ty - a[2] * s * 0.6f + a[1] * s);
            path.lineTo(tx - a[1] * s * 0.6f - a[2] * s, ty - a[2] * s * 0.6f - a[1] * s);
            path.close();
            c.drawPath(path, fill);
        }
        fill.setColor(col(base, 1f));
        c.drawRect(dpadX - arm, dpadY - arm, dpadX + arm, dpadY + arm, fill);

        // face buttons (Xbox layout: A bottom, B right, X left, Y top)
        text.setTextSize(btnR * 0.9f);
        String[] names = { "A", "B", "X", "Y" };
        int[] bits = { A, B, X, Y };
        int[] tints = { Color.rgb(90, 190, 110), Color.rgb(220, 90, 90), Color.rgb(90, 140, 230), Color.rgb(230, 200, 80) };
        for (int i = 0; i < 4; i++) {
            float[] p = buttonPos(bits[i]);
            boolean on = (mask & bits[i]) != 0;
            fill.setColor(col(on ? tints[i] : base, 1f));
            c.drawCircle(p[0], p[1], btnR, fill);
            stroke.setColor(col(tints[i], 0.9f));
            c.drawCircle(p[0], p[1], btnR, stroke);
            text.setColor(col(on ? Color.WHITE : tints[i], 1f));
            c.drawText(names[i], p[0], p[1] - (text.descent() + text.ascent()) / 2, text);
        }

        drawGear(c, (mask & GEAR) != 0, base, lit, edge);
        drawFF(c, ffOn || (mask & FF) != 0, base, lit, edge);
        drawMapBtn(c, (mask & MAPBTN) != 0, base, lit, edge);
        if (pocket != 0) drawPocket(c, (mask & POCKET) != 0, base, lit, edge);
        if (cycleZoom != null) drawZoom(c, (mask & ZOOMBTN) != 0, base, lit, edge);

        // start / select pills
        if (hasSelect) drawPill(c, selectRect, "SELECT", (mask & SELECT) != 0, base, lit, edge);
        drawPill(c, startRect, "START", (mask & START) != 0, base, lit, edge);
    }

    private void drawGear(Canvas c, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on ? lit : base, 1f));
        c.drawCircle(gearX, gearY, gearR, fill);
        fill.setColor(col(edge, 0.9f));
        float rIn = gearR * 0.42f, rOut = gearR * 0.68f, tooth = gearR * 0.16f;
        for (int i = 0; i < 8; i++) {
            double a = Math.PI * 2 * i / 8;
            float cx = gearX + (float) Math.cos(a) * rOut, cy = gearY + (float) Math.sin(a) * rOut;
            c.drawCircle(cx, cy, tooth, fill);
        }
        c.drawCircle(gearX, gearY, rOut * 0.95f, fill);
        fill.setColor(col(on ? lit : base, 1f));
        c.drawCircle(gearX, gearY, rIn * 0.7f, fill);
    }

    /** the pocket: a ball in the colour of the shield in it */
    private void drawPocket(Canvas c, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on ? lit : base, 1f));
        c.drawCircle(pocketX, pocketY, pocketR, fill);
        stroke.setStrokeWidth(pocketR * 0.1f);
        stroke.setColor(col(SHIELDS[pocket], 1f));
        c.drawCircle(pocketX, pocketY, pocketR, stroke);
        fill.setColor(col(SHIELDS[pocket], 1f));
        c.drawCircle(pocketX, pocketY - pocketR * 0.18f, pocketR * 0.42f, fill);
        fill.setColor(col(Color.WHITE, 0.75f));
        c.drawCircle(pocketX - pocketR * 0.14f, pocketY - pocketR * 0.33f, pocketR * 0.11f, fill);
        text.setColor(col(edge, 1f));
        text.setTextSize(pocketR * 0.3f);
        c.drawText("POCKET", pocketX, pocketY + pocketR * 0.65f, text);
    }

    /** round button with a magnifier and a minus (zoom out); the level is shown as 0-2 dots under it */
    private void drawZoom(Canvas c, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on || zoomLevel > 0 ? lit : base, 1f));
        c.drawCircle(zoomX, zoomY, zoomR, fill);
        float lr = zoomR * 0.34f, lx = zoomX - zoomR * 0.1f, ly = zoomY - zoomR * 0.1f;
        float oldW = stroke.getStrokeWidth();
        stroke.setStrokeWidth(Math.max(2f, zoomR * 0.13f));
        stroke.setColor(col(zoomLevel > 0 ? Color.WHITE : edge, 0.95f));
        c.drawCircle(lx, ly, lr, stroke);
        float d = lr * 0.72f;
        c.drawLine(lx + d, ly + d, lx + d + zoomR * 0.3f, ly + d + zoomR * 0.3f, stroke);
        c.drawLine(lx - lr * 0.5f, ly, lx + lr * 0.5f, ly, stroke);
        stroke.setStrokeWidth(oldW);
        float dr = zoomR * 0.11f, dy = zoomY + zoomR + dr * 2.2f;
        for (int i = 0; i < 2; i++) {
            fill.setColor(i < zoomLevel ? col(lit, 1f) : col(edge, 0.5f));
            c.drawCircle(zoomX + (i - 0.5f) * dr * 3f, dy, dr, fill);
        }
    }

    /** simple folded-map icon */
    private void drawMapBtn(Canvas c, boolean on, int base, int lit, int edge) {
        int saved = -1;
        if (!mapEnabled) saved = c.saveLayerAlpha(mapX - mapR * 2, mapY - mapR * 2, mapX + mapR * 2, mapY + mapR * 2, 70);
        drawMapBtnInner(c, on, base, lit, edge);
        if (saved >= 0) c.restoreToCount(saved);
    }

    private void drawMapBtnInner(Canvas c, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on ? lit : base, 1f));
        c.drawCircle(mapX, mapY, mapR, fill);
        float w = mapR * 1.1f, h = mapR * 0.8f, x0 = mapX - w / 2, y0 = mapY - h / 2;
        path.reset();
        path.moveTo(x0, y0 + h * 0.12f);
        path.lineTo(x0 + w / 3, y0);
        path.lineTo(x0 + 2 * w / 3, y0 + h * 0.12f);
        path.lineTo(x0 + w, y0);
        path.lineTo(x0 + w, y0 + h * 0.88f);
        path.lineTo(x0 + 2 * w / 3, y0 + h);
        path.lineTo(x0 + w / 3, y0 + h * 0.88f);
        path.lineTo(x0, y0 + h);
        path.close();
        fill.setColor(col(edge, 0.95f));
        c.drawPath(path, fill);
        stroke.setColor(col(on ? lit : base, 1f));
        c.drawLine(x0 + w / 3, y0, x0 + w / 3, y0 + h * 0.88f, stroke);
        c.drawLine(x0 + 2 * w / 3, y0 + h * 0.12f, x0 + 2 * w / 3, y0 + h, stroke);
    }

    private void drawFF(Canvas c, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on ? lit : base, 1f));
        c.drawCircle(ffX, ffY, ffR, fill);
        fill.setColor(col(on ? Color.WHITE : edge, 0.95f));
        float s = ffR * 0.42f;
        for (int i = 0; i < 2; i++) {
            float ox = ffX - s * 0.9f + i * s * 0.95f;
            path.reset();
            path.moveTo(ox, ffY - s);
            path.lineTo(ox + s, ffY);
            path.lineTo(ox, ffY + s);
            path.close();
            c.drawPath(path, fill);
        }
        if (ffOn) {
            text.setTextSize(ffR * 0.7f);
            text.setColor(col(lit, 1f));
            c.drawText(ffSpeed + "x", ffX, ffY + ffR + text.getTextSize() * 1.05f, text);
        }
    }

    private void drawPill(Canvas c, RectF r, String label, boolean on, int base, int lit, int edge) {
        fill.setColor(col(on ? lit : base, 1f));
        float rad = r.height() / 2;
        c.drawRoundRect(r, rad, rad, fill);
        text.setTextSize(r.height() * 0.5f);
        text.setColor(col(edge, 1f));
        c.drawText(label, r.centerX(), r.centerY() - (text.descent() + text.ascent()) / 2, text);
    }
}
