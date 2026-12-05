// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.util.TypedValue;
import android.view.GestureDetector;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * sonicmania-mobile: in-game level map overlay. Pauses the engine loop, then renders the level that
 * is currently loaded (tile layers, objects drawn by their own Draw code, a still backdrop) straight
 * from the user's game data, with pan / pinch-zoom and a marker at the player's position.
 * Browse mode (#9, opened from the menus): an act picker; each act is loaded frozen (nothing runs) and its map shown,
 * the marker at its start; closing loads the menu again.
 */
public class MapOverlayView extends FrameLayout {
    private static final int CHUNK = 256, MAX_BITMAPS = 120, BACK_W = 424, BACK_H = 240;

    public interface Listener { void onClosed(); }

    // --- scene data
    static class Layer { int index, drawGroup, w, h; String name; }
    static class Obj { String name; int x, y, slot; String group; Stamp stamp; }
    static class Stamp { int ox, oy, w, h; Bitmap bmp; }

    private final List<Layer> layers = new ArrayList<>();
    private final List<Obj> objects = new ArrayList<>();
    private final Map<String, Set<String>> groups = new HashMap<>();
    private final Map<String, Boolean> show = new LinkedHashMap<>();
    private int worldW = 1, worldH = 1;
    private Bitmap backdrop;
    private final int[] player = new int[4];
    private Stamp ringStamp;
    private Stamp playerStamp; // player as drawn by the game at the moment the map opened

    // --- view state (world px at viewport top-left, zoom = screen px per world px)
    private float camX, camY, zoom = 1f;
    private float flingVX, flingVY; // world px per second, decays with friction
    private long flingLast;
    private boolean ready = false;

    // --- chunk cache (LRU by access order); rendering happens on the worker thread
    private final LinkedHashMap<String, Bitmap> cache = new LinkedHashMap<>(64, 0.75f, true);
    private final Set<String> emptyChunks = new HashSet<>();
    private final Set<String> pending = new HashSet<>();
    private final HandlerThread worker = new HandlerThread("map");
    private final Handler bg, ui = new Handler(Looper.getMainLooper());
    private final int[] chunkBuf = new int[CHUNK * CHUNK];

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bmpPaint = new Paint();
    private final MapCanvas canvasView;
    private final TextView status;
    private final LinearLayout topBar;
    private final LinearLayout menu;
    private final Listener listener;
    private final ScaleGestureDetector scaler;
    private final GestureDetector gestures;
    private volatile boolean closed = false;

    // browse mode (#9)
    private final boolean browse;
    private final int[] origin = new int[2]; // the menu scene to go back to
    private volatile boolean actLoaded = false, loading = false;
    private volatile int gen = 0;                     // bumped per act: chunk keys of an earlier act are dropped
    private TextView title;
    private android.widget.ScrollView picker;

    private int dp(float v) { return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()); }

    public MapOverlayView(Context ctx, Listener listener) { this(ctx, listener, false); }

    public MapOverlayView(Context ctx, Listener listener, boolean browse) {
        super(ctx);
        this.listener = listener;
        this.browse   = browse;
        setBackgroundColor(Color.rgb(11, 11, 16));
        setClickable(true); // swallow touches meant for the game below

        show.put("special", true);
        show.put("breakable", true);
        show.put("gimmicks", true);
        show.put("enemies", true);
        show.put("rings", true);
        loadGroups(ctx);

        canvasView = new MapCanvas(ctx);
        addView(canvasView, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        status = new TextView(ctx);
        status.setTextColor(Color.rgb(170, 170, 190));
        status.setTextSize(12);
        status.setBackgroundColor(Color.argb(220, 21, 21, 29));
        status.setPadding(dp(8), dp(4), dp(8), dp(4));
        status.setText("Opening map…");
        LayoutParams sl = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.START);
        sl.setMargins(dp(8), 0, 0, dp(8));
        addView(status, sl);

        topBar = buildTopBar(ctx);
        addView(topBar, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.TOP));
        menu = buildMenu(ctx);
        menu.setVisibility(GONE);
        addView(menu, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.START));
        if (browse) {
            picker = new android.widget.ScrollView(ctx);
            picker.setBackgroundColor(Color.argb(245, 16, 16, 24));
            picker.setVisibility(GONE);
            addView(picker, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
            topBar.bringToFront();
        }

        // keep the bar clear of the status bar / camera cutout (and the status text above the nav bar)
        setOnApplyWindowInsetsListener((v, insets) -> {
            int top = 0, bottom = 0;
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets in = insets.getInsets(android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.displayCutout());
                top = in.top;
                bottom = in.bottom;
            } else {
                top = insets.getSystemWindowInsetTop();
                bottom = insets.getSystemWindowInsetBottom();
            }
            topBar.setPadding(dp(6), top + dp(4), dp(6), dp(4));
            ((LayoutParams) menu.getLayoutParams()).topMargin = top + dp(52);
            if (picker != null) {
                ((LayoutParams) picker.getLayoutParams()).topMargin = top + dp(52);
                picker.requestLayout();
            }
            ((LayoutParams) status.getLayoutParams()).bottomMargin = bottom + dp(8);
            menu.requestLayout();
            status.requestLayout();
            return insets;
        });
        setFocusable(true);
        setFocusableInTouchMode(true);


        scaler = new ScaleGestureDetector(ctx, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override
            public boolean onScale(ScaleGestureDetector d) {
                zoomAt(d.getFocusX(), d.getFocusY(), d.getScaleFactor());
                return true;
            }
        });
        gestures = new GestureDetector(ctx, new GestureDetector.SimpleOnGestureListener() {
            @Override
            public boolean onScroll(MotionEvent e1, MotionEvent e2, float dx, float dy) {
                camX += dx / zoom;
                camY += dy / zoom;
                canvasView.invalidate();
                return true;
            }

            @Override
            public boolean onDown(MotionEvent e) {
                flingVX = flingVY = 0; // touching stops a glide
                if (menu.getVisibility() == VISIBLE) menu.setVisibility(GONE);
                return true;
            }

            @Override
            public boolean onFling(MotionEvent e1, MotionEvent e2, float vx, float vy) {
                flingVX = -vx / zoom;
                flingVY = -vy / zoom;
                flingLast = SystemClock.uptimeMillis();
                canvasView.invalidate();
                return true;
            }

            @Override
            public boolean onDoubleTap(MotionEvent e) {
                zoomAt(e.getX(), e.getY(), 2f);
                return true;
            }
        });

        worker.start();
        bg = new Handler(worker.getLooper());
        if (browse)
            openBrowse();
        else
            open();
    }

    // ---------------------------------------------------------------------------------- setup

    private void loadGroups(Context ctx) {
        try (InputStream in = ctx.getAssets().open("object-groups.json")) {
            byte[] buf = new byte[in.available()];
            int n = in.read(buf);
            JSONObject j = new JSONObject(new String(buf, 0, n, StandardCharsets.UTF_8));
            for (Iterator<String> it = j.keys(); it.hasNext();) {
                String k = it.next();
                JSONArray a = j.getJSONArray(k);
                Set<String> set = new HashSet<>();
                for (int i = 0; i < a.length(); i++) set.add(a.getString(i));
                groups.put(k, set);
            }
        } catch (Exception ignored) {}
    }

    private boolean inGroup(String g, String name) {
        Set<String> s = groups.get(g);
        return s != null && s.contains(name);
    }

    private String groupOf(String name, int drawGroup) {
        if (inGroup("hidden", name) || drawGroup >= 14) return "hidden";
        if (inGroup("special", name)) return "special";
        if (inGroup("rings", name)) return "rings";
        if (inGroup("enemies", name)) return "enemies";
        if (inGroup("breakable", name) || name.contains("Breakable") || name.contains("Collapsing") || name.contains("Crumbl")) return "breakable";
        return "gimmicks";
    }

    private LinearLayout buildTopBar(Context ctx) {
        LinearLayout bar = new LinearLayout(ctx);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setBackgroundColor(Color.argb(200, 21, 21, 29));
        bar.setPadding(dp(6), dp(4), dp(6), dp(4));
        bar.setGravity(Gravity.CENTER_VERTICAL);

        TextView burger = iconButton(ctx, "☰");
        burger.setOnClickListener(v -> menu.setVisibility(menu.getVisibility() == VISIBLE ? GONE : VISIBLE));
        bar.addView(burger, new LinearLayout.LayoutParams(dp(48), dp(44)));

        title = new TextView(ctx);
        title.setText(browse ? "Level maps  ▾" : "Map");
        if (browse)
            title.setOnClickListener(v -> { if (!loading) picker.setVisibility(picker.getVisibility() == VISIBLE ? GONE : VISIBLE); });
        title.setTextColor(Color.rgb(200, 200, 220));
        title.setTextSize(16);
        title.setGravity(Gravity.CENTER_VERTICAL);
        bar.addView(title, new LinearLayout.LayoutParams(0, dp(44), 1f));

        TextView close = iconButton(ctx, "✕");
        close.setOnClickListener(v -> close());
        bar.addView(close, new LinearLayout.LayoutParams(dp(48), dp(44)));
        return bar;
    }

    private TextView iconButton(Context ctx, String glyph) {
        TextView t = new TextView(ctx);
        t.setText(glyph);
        t.setTextSize(22);
        t.setTextColor(Color.WHITE);
        t.setGravity(Gravity.CENTER);
        return t;
    }

    /** burger dropdown: object group toggles + "Find me" */
    private LinearLayout buildMenu(Context ctx) {
        LinearLayout m = new LinearLayout(ctx);
        m.setOrientation(LinearLayout.VERTICAL);
        m.setBackgroundColor(Color.argb(240, 21, 21, 29));
        m.setPadding(dp(8), dp(8), dp(8), dp(8));
        String[][] labels = { { "special", "Special rings" }, { "breakable", "Breakables" }, { "gimmicks", "Gimmicks" }, { "enemies", "Enemies" }, { "rings", "Rings" } };
        for (String[] l : labels) m.addView(chip(ctx, l[1], l[0]));
        TextView me = chip(ctx, browse ? "Start" : "Find me", null);
        me.setOnClickListener(v -> { m.setVisibility(GONE); flingVX = flingVY = 0; centerOnPlayer(); });
        m.addView(me);
        return m;
    }

    private TextView chip(Context ctx, String text, String key) {
        TextView t = new TextView(ctx);
        t.setText(text);
        t.setTextSize(13);
        t.setPadding(dp(10), dp(6), dp(10), dp(6));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(170), LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(6);
        t.setPadding(dp(12), dp(10), dp(12), dp(10));
        t.setLayoutParams(lp);
        Runnable style = () -> {
            boolean on = key == null || Boolean.TRUE.equals(show.get(key));
            t.setBackgroundColor(on ? Color.rgb(140, 150, 230) : Color.rgb(34, 34, 46));
            t.setTextColor(on ? Color.rgb(12, 12, 20) : Color.WHITE);
        };
        style.run();
        if (key != null) {
            t.setOnClickListener(v -> {
                show.put(key, !Boolean.TRUE.equals(show.get(key)));
                style.run();
                canvasView.invalidate();
            });
        }
        return t;
    }

    /** Pause the engine loop, then load everything on the worker thread. */
    private void open() {
        bg.post(() -> {
            if (pauseLoop())
                loadScene();
        });
    }

    /** Worker thread: park the engine's main loop (true once it is parked). */
    private boolean pauseLoop() {
        long t0 = SystemClock.uptimeMillis();
        while (!RSDK.nativeMapPause(true)) {
            if (SystemClock.uptimeMillis() - t0 > 2000) {
                ui.post(() -> status.setText("Could not pause the game."));
                return false;
            }
            SystemClock.sleep(10);
        }
        return true;
    }

    /** Browse mode: park the menu, then list the acts (Mania Mode's scenes) to pick from. */
    private void openBrowse() {
        status.setText("Pick an act");
        bg.post(() -> {
            if (!pauseLoop())
                return;
            RSDK.nativeMapCurrent(origin);
            List<String[]> acts = new ArrayList<>(); // name, category, pos
            try {
                JSONArray cats = new JSONArray(RSDK.nativeMapScenes());
                for (int c = 0; c < cats.length(); c++) {
                    JSONObject cat = cats.getJSONObject(c);
                    if (!cat.getString("name").equals("Mania Mode"))
                        continue;
                    JSONArray sc = cat.getJSONArray("scenes");
                    String zone = "";
                    for (int i = 0; i < sc.length(); i++) {
                        JSONObject e = sc.getJSONObject(i);
                        // only a zone's first act carries its name ("Green Hill Zone 1", then "2"); the later ones get
                        // it from there ("Stardust Speedway Zone 2M", "Mirage Saloon Zone 1K": the game's own variants)
                        String n = e.getString("name").trim();
                        if (!n.isEmpty() && !Character.isDigit(n.charAt(0)))
                            zone = n.replaceAll("\\s+\\S*\\d\\S*$", "");
                        else if (!zone.isEmpty())
                            n = zone + " " + n;
                        acts.add(new String[] { n, String.valueOf(c), String.valueOf(e.getInt("pos")) });
                    }
                }
            } catch (Exception ignored) {}
            ui.post(() -> {
                LinearLayout list = new LinearLayout(getContext());
                list.setOrientation(LinearLayout.VERTICAL);
                list.setPadding(dp(8), dp(4), dp(8), dp(24));
                for (String[] a : acts) {
                    TextView row = new TextView(getContext());
                    row.setText(a[0]);
                    row.setTextColor(Color.WHITE);
                    row.setTextSize(16);
                    row.setPadding(dp(14), dp(12), dp(14), dp(12));
                    row.setOnClickListener(v -> loadAct(a[0], Integer.parseInt(a[1]), Integer.parseInt(a[2])));
                    list.addView(row);
                }
                if (acts.isEmpty())
                    status.setText("No acts found.");
                picker.addView(list);
                picker.setVisibility(VISIBLE);
            });
        });
    }

    /** Browse mode: load an act frozen (a few frames run so it settles), then read it as the in-game map does. */
    private void loadAct(String name, int category, int pos) {
        if (loading || closed)
            return;
        loading = true;
        picker.setVisibility(GONE);
        menu.setVisibility(GONE);
        title.setText(name + "  ▾");
        status.setText("Loading " + name + "…");
        ready = false;
        gen++;
        for (Bitmap b : cache.values()) b.recycle();
        cache.clear();
        emptyChunks.clear();
        pending.clear();
        backdrop = null;
        playerStamp = null;
        ringStamp = null;
        flingVX = flingVY = 0;
        canvasView.invalidate();
        bg.post(() -> {
            layers.clear();
            objects.clear();
            worldW = worldH = 1;
            RSDK.nativeMapLoad(category, pos);
            actLoaded = true;
            long t0 = SystemClock.uptimeMillis();
            while (RSDK.nativeMapStatus() != 1) {
                if (closed) return;
                if (SystemClock.uptimeMillis() - t0 > 30000) {
                    ui.post(() -> { status.setText("Could not load " + name + "."); loading = false; });
                    return;
                }
                SystemClock.sleep(20);
            }
            if (pauseLoop())
                loadScene();
            else
                ui.post(() -> loading = false);
        });
    }

    /** Worker thread, loop parked: read the loaded scene (layers, objects, player, backdrop, object sprites). */
    private void loadScene() {
        final int myGen = gen;
        {
            try {
                JSONObject info = new JSONObject(RSDK.nativeMapInfo());
                JSONArray ls = info.getJSONArray("layers");
                for (int i = 0; i < ls.length(); i++) {
                    JSONObject o = ls.getJSONObject(i);
                    Layer l = new Layer();
                    l.index = o.getInt("index");
                    l.name = o.getString("name");
                    l.drawGroup = o.getInt("drawGroup");
                    l.w = o.getInt("w");
                    l.h = o.getInt("h");
                    if (l.name.startsWith("FG") || l.name.startsWith("Foreground") || ls.length() == 1) {
                        layers.add(l);
                        worldW = Math.max(worldW, l.w * 16);
                        worldH = Math.max(worldH, l.h * 16);
                    }
                }
                layers.sort((a, b) -> a.drawGroup - b.drawGroup);
                JSONArray os = info.getJSONArray("objects");
                for (int i = 0; i < os.length(); i++) {
                    JSONArray a = os.getJSONArray(i);
                    Obj o = new Obj();
                    o.name = a.getString(0);
                    o.x = a.getInt(1);
                    o.y = a.getInt(2);
                    o.slot = a.getInt(3);
                    o.group = groupOf(o.name, a.getInt(4));
                    if (!o.group.equals("hidden")) objects.add(o);
                }
            } catch (Exception e) {
                ui.post(() -> { status.setText("Map unavailable here."); loading = false; });
                return;
            }
            RSDK.nativeMapPlayer(player);
            {
                int[] pbuf = new int[512 * 240];
                int[] pm = new int[7];
                if (player[3] != 0 && RSDK.nativeMapSprite(0, pbuf, pm)) {
                    Stamp ps = new Stamp();
                    ps.ox = pm[0]; ps.oy = pm[1]; ps.w = pm[2]; ps.h = pm[3];
                    ps.bmp = Bitmap.createBitmap(pbuf, 0, ps.w, ps.w, ps.h, Bitmap.Config.ARGB_8888);
                    ui.post(() -> playerStamp = ps);
                }
            }

            int[] back = new int[BACK_W * BACK_H];
            RSDK.nativeMapBackdrop(player[0] - BACK_W / 2, player[1] - BACK_H / 2, BACK_W, BACK_H, back);
            Bitmap bd = Bitmap.createBitmap(back, BACK_W, BACK_H, Bitmap.Config.ARGB_8888);

            ui.post(() -> {
                backdrop = bd;
                zoom = 1.5f;
                ready = true;
                loading = false; // browse mode: another act can be picked (the object sprites below then stop)
                centerOnPlayer();
                status.setText("Drawing objects…");
            });

            // object sprites, deduplicated by pixel content
            int[] spr = new int[512 * 240];
            int[] meta = new int[7];
            HashMap<String, Stamp> unique = new HashMap<>();
            for (Obj o : objects) {
                if (closed || myGen != gen) return;
                if (!RSDK.nativeMapSprite(o.slot, spr, meta)) {
                    if (o.group.equals("gimmicks")) o.group = "logic";
                    continue;
                }
                String key = meta[4] + ":" + meta[2] + "x" + meta[3];
                Stamp st = unique.get(key);
                if (st == null) {
                    st = new Stamp();
                    st.ox = meta[0];
                    st.oy = meta[1];
                    st.w = meta[2];
                    st.h = meta[3];
                    st.bmp = Bitmap.createBitmap(spr, 0, st.w, st.w, st.h, Bitmap.Config.ARGB_8888);
                    unique.put(key, st);
                }
                final Stamp fst = st;
                ui.post(() -> {
                    o.stamp = fst;
                    if (ringStamp == null && o.name.equals("Ring")) ringStamp = fst;
                });
            }
            int specials = 0, breakables = 0;
            for (Obj o : objects) {
                if (o.group.equals("special")) specials++;
                if (o.group.equals("breakable")) breakables++;
            }
            final String s = specials + " special rings · " + breakables + " breakables";
            ui.post(() -> { status.setText(s); canvasView.invalidate(); });
        }
    }

    public void close() {
        if (closed) return;
        closed = true;
        bg.post(() -> {
            if (browse && actLoaded)
                RSDK.nativeMapReturn(origin[0], origin[1]); // the menu again (resumes the loop and the sound)
            else
                RSDK.nativeMapPause(false);
            ui.post(() -> {
                for (Bitmap b : cache.values()) b.recycle();
                cache.clear();
                worker.quitSafely();
                if (getParent() instanceof android.view.ViewGroup) ((android.view.ViewGroup) getParent()).removeView(this);
                if (listener != null) listener.onClosed();
            });
        });
    }

    private void centerOnPlayer() {
        float vw = canvasView.getWidth() > 0 ? canvasView.getWidth() : getResources().getDisplayMetrics().widthPixels;
        float vh = canvasView.getHeight() > 0 ? canvasView.getHeight() : getResources().getDisplayMetrics().heightPixels;
        camX = player[0] - vw / 2 / zoom;
        camY = player[1] - vh / 2 / zoom;
        canvasView.invalidate();
    }

    private void zoomAt(float sx, float sy, float f) {
        float wx = camX + sx / zoom, wy = camY + sy / zoom;
        zoom = Math.max(0.03f, Math.min(6f, zoom * f));
        camX = wx - sx / zoom;
        camY = wy - sy / zoom;
        canvasView.invalidate();
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        if (e.getKeyCode() == android.view.KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP) {
                if (menu.getVisibility() == VISIBLE) menu.setVisibility(GONE);
                else close();
            }
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        scaler.onTouchEvent(e);
        if (!scaler.isInProgress()) gestures.onTouchEvent(e);
        return true;
    }

    // ---------------------------------------------------------------------------------- rendering

    private void requestChunk(Layer l, int cx, int cy, int lvl, String key) {
        if (pending.contains(key)) return;
        pending.add(key);
        final int g = gen;
        bg.post(() -> {
            if (closed || g != gen) { ui.post(() -> pending.remove(key)); return; }
            RSDK.nativeMapRender(l.index, (cx * CHUNK) << lvl, (cy * CHUNK) << lvl, CHUNK, CHUNK, lvl, chunkBuf);
            boolean any = false;
            for (int p : chunkBuf) if ((p >>> 24) != 0) { any = true; break; }
            Bitmap b = any ? Bitmap.createBitmap(chunkBuf, CHUNK, CHUNK, Bitmap.Config.ARGB_8888) : null;
            ui.post(() -> {
                pending.remove(key);
                if (closed || g != gen) { if (b != null) b.recycle(); return; }
                if (b == null) emptyChunks.add(key);
                else cache.put(key, b);
                canvasView.invalidate();
            });
        });
    }

    private void evict(Set<String> visible) {
        int cap = Math.max(MAX_BITMAPS, visible.size() * 2);
        Iterator<Map.Entry<String, Bitmap>> it = cache.entrySet().iterator();
        while (cache.size() > cap && it.hasNext()) {
            Map.Entry<String, Bitmap> e = it.next();
            if (visible.contains(e.getKey())) continue;
            e.getValue().recycle();
            it.remove();
        }
    }

    private class MapCanvas extends View {
        private final Path arrow = new Path();
        private final RectF rect = new RectF();

        MapCanvas(Context c) { super(c); }

        @Override
        protected void onDraw(Canvas c) {
            int vw = getWidth(), vh = getHeight();
            if (!ready) return;

            // momentum: glide after a fling, exponential friction
            if (flingVX != 0 || flingVY != 0) {
                long now = SystemClock.uptimeMillis();
                float dt = Math.min(0.05f, (now - flingLast) / 1000f);
                flingLast = now;
                camX += flingVX * dt;
                camY += flingVY * dt;
                float decay = (float) Math.exp(-3.2 * dt);
                flingVX *= decay;
                flingVY *= decay;
                if (Math.abs(flingVX) * zoom < 20 && Math.abs(flingVY) * zoom < 20) flingVX = flingVY = 0;
            }

            if (backdrop != null) {
                float k = Math.max(vw / (float) BACK_W, vh / (float) BACK_H);
                float bw = BACK_W * k, bh = BACK_H * k;
                rect.set((vw - bw) / 2, (vh - bh) / 2, (vw + bw) / 2, (vh + bh) / 2);
                bmpPaint.setFilterBitmap(true);
                c.drawBitmap(backdrop, null, rect, bmpPaint);
                c.drawColor(Color.argb(115, 11, 11, 16));
            }

            // tile layers: mip level so a chunk texel is about one screen px
            int lvl = Math.max(0, Math.min(5, (int) Math.floor(Math.log(1 / zoom) / Math.log(2) + 1e-6)));
            float size = CHUNK << lvl;
            bmpPaint.setFilterBitmap(zoom * (1 << lvl) < 1f);
            Set<String> visible = new HashSet<>();
            for (Layer l : layers) {
                int mx = (int) Math.ceil(l.w * 16 / size) - 1, my = (int) Math.ceil(l.h * 16 / size) - 1;
                int x0 = Math.max(0, (int) Math.floor(camX / size)), x1 = Math.min(mx, (int) Math.floor((camX + vw / zoom) / size));
                int y0 = Math.max(0, (int) Math.floor(camY / size)), y1 = Math.min(my, (int) Math.floor((camY + vh / zoom) / size));
                for (int cy = y0; cy <= y1; cy++)
                    for (int cx = x0; cx <= x1; cx++) {
                        String key = gen + ":" + l.index + ":" + lvl + ":" + cx + ":" + cy;
                        visible.add(key);
                        if (emptyChunks.contains(key)) continue;
                        Bitmap b = cache.get(key);
                        if (b == null) { requestChunk(l, cx, cy, lvl, key); continue; }
                        float sx0 = Math.round((cx * size - camX) * zoom), sy0 = Math.round((cy * size - camY) * zoom);
                        float sx1 = Math.round(((cx + 1) * size - camX) * zoom), sy1 = Math.round(((cy + 1) * size - camY) * zoom);
                        rect.set(sx0, sy0, sx1, sy1);
                        c.drawBitmap(b, null, rect, bmpPaint);
                    }
            }
            evict(visible);

            // objects
            c.save();
            c.scale(zoom, zoom);
            c.translate(-camX, -camY);
            float vx0 = camX - 128, vy0 = camY - 128, vx1 = camX + vw / zoom + 128, vy1 = camY + vh / zoom + 128;
            Paint sp = new Paint();
            sp.setFilterBitmap(zoom < 1f);
            for (Obj o : objects) {
                if (!Boolean.TRUE.equals(show.get(o.group))) continue;
                if (o.x < vx0 || o.x > vx1 || o.y < vy0 || o.y > vy1) continue;
                if (o.group.equals("special")) {
                    float k = Math.max(2.5f, 0.6f / zoom);
                    if (ringStamp != null) {
                        rect.set(o.x - ringStamp.w * k / 2, o.y - ringStamp.h * k / 2, o.x + ringStamp.w * k / 2, o.y + ringStamp.h * k / 2);
                        c.drawBitmap(ringStamp.bmp, null, rect, sp);
                    }
                    continue;
                }
                if (o.stamp != null) c.drawBitmap(o.stamp.bmp, o.x + o.stamp.ox, o.y + o.stamp.oy, sp);
                if (o.group.equals("breakable")) {
                    float bx = o.stamp != null ? o.x + o.stamp.ox : o.x - 16, by = o.stamp != null ? o.y + o.stamp.oy : o.y - 16;
                    float bw = o.stamp != null ? o.stamp.w : 32, bh = o.stamp != null ? o.stamp.h : 32;
                    paint.setStyle(Paint.Style.FILL);
                    paint.setColor(Color.argb(56, 255, 150, 40));
                    c.drawRect(bx, by, bx + bw, by + bh, paint);
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth(2 / zoom);
                    paint.setPathEffect(new DashPathEffect(new float[] { 6 / zoom, 4 / zoom }, 0));
                    paint.setColor(Color.argb(242, 255, 150, 40));
                    c.drawRect(bx, by, bx + bw, by + bh, paint);
                    paint.setPathEffect(null);
                }
            }

            // player: pulsing highlight ring, then the player exactly as the game drew it when the map
            // opened (pose + facing); a simple arrow only if that capture failed
            float pulse = (SystemClock.uptimeMillis() % 1200) / 1200f;
            float r = Math.max(22, 18 / zoom) * (1 + pulse * 0.6f);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(3 / zoom);
            paint.setColor(Color.argb((int) (255 * (1 - pulse)), 255, 220, 80));
            c.drawCircle(player[0], player[1], r, paint);
            if (playerStamp != null) {
                // keep him visible when zoomed far out
                float k = Math.max(1f, 0.5f / zoom);
                rect.set(player[0] + playerStamp.ox * k, player[1] + playerStamp.oy * k,
                         player[0] + (playerStamp.ox + playerStamp.w) * k, player[1] + (playerStamp.oy + playerStamp.h) * k);
                c.drawBitmap(playerStamp.bmp, null, rect, sp);
            } else {
                paint.setStyle(Paint.Style.FILL);
                paint.setColor(Color.rgb(255, 80, 80));
                float a = 12 / zoom, dir = player[2] != 0 ? -1 : 1;
                arrow.reset();
                arrow.moveTo(player[0] + dir * a, player[1]);
                arrow.lineTo(player[0] - dir * a * 0.7f, player[1] - a * 0.8f);
                arrow.lineTo(player[0] - dir * a * 0.3f, player[1]);
                arrow.lineTo(player[0] - dir * a * 0.7f, player[1] + a * 0.8f);
                arrow.close();
                c.drawPath(arrow, paint);
            }
            c.restore();
            postInvalidateOnAnimation(); // keep the marker pulsing
        }
    }
}
