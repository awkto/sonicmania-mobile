package org.rems.rsdkv5;

import static android.os.Build.VERSION.SDK_INT;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;

import com.google.androidgamesdk.GameActivity;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;

/**
 * Game activity. sonicmania-mobile changes:
 * - game files live in a plain app-managed folder (Prefs.gameDir), no folder picker / SAF
 * - orientation comes from settings (default portrait) and never auto-rotates
 * - portrait: 4:3 game on top, touch controls below; landscape: controls overlaid
 */
public class RSDK extends GameActivity {
    static {
        // https://developer.android.com/ndk/guides/cpp-support#shared_runtimes
        System.loadLibrary("c++_shared");
        System.loadLibrary("RetroEngine");
    }

    private static File baseDir = null;
    private static OutputStream log = null;

    private LoadingIcon loadingIcon;
    private TouchControlsView touchControls;
    private boolean portrait = true;

    public int pixWidth;
    public int pixHeight;

    public void setPixSize(int width, int height) {
        pixWidth = width;
        pixHeight = height;
    }

    private boolean fullscreen = false;

    private void hideSystemUI() {
        View decorView = getWindow().getDecorView();
        WindowInsetsControllerCompat controller = new WindowInsetsControllerCompat(getWindow(), decorView);
        if (!fullscreen) {
            // settings: keep status + navigation bars visible, lay the game out between them
            WindowCompat.setDecorFitsSystemWindows(getWindow(), true);
            controller.show(WindowInsetsCompat.Type.systemBars());
            getWindow().setStatusBarColor(android.graphics.Color.BLACK);
            getWindow().setNavigationBarColor(android.graphics.Color.BLACK);
            return;
        }
        if (SDK_INT >= Build.VERSION_CODES.P) {
            getWindow().getAttributes().layoutInDisplayCutoutMode = portrait
                    // portrait: keep the game screen below the camera punch-hole
                    ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER
                    : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }

        WindowCompat.setDecorFitsSystemWindows(getWindow(), false);
        controller.hide(WindowInsetsCompat.Type.systemBars());
        controller.hide(WindowInsetsCompat.Type.displayCutout());
        controller.setSystemBarsBehavior(WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        portrait = Prefs.portrait(this);
        fullscreen = Prefs.fullscreen(this);
        setRequestedOrientation(portrait ? ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                : ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);

        baseDir = Prefs.gameDir(this);
        Prefs.applyZoom(this);
        if (!Prefs.hasData(this)) {
            // launched without data (e.g. from recents) -> go through the launcher
            startActivity(new Intent(this, Launcher.class));
            finish();
        }

        hideSystemUI();
        if (fullscreen)
            getWindow().setFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        try {
            if (log == null)
                log = new FileOutputStream(new File(baseDir, "log.txt"), true);
        } catch (IOException e) {
            e.printStackTrace();
        }

        loadingIcon = new LoadingIcon(this, this);
        super.onCreate(savedInstanceState);
    }

    /** FrameLayout that is width x (width * 3/4) -- the 4:3 game screen; full height for the portrait menus. */
    static class AspectFrameLayout extends FrameLayout {
        boolean full;
        AspectFrameLayout(Context ctx) { super(ctx); }

        @Override
        protected void onMeasure(int widthSpec, int heightSpec) {
            int w = View.MeasureSpec.getSize(widthSpec);
            int h = full ? View.MeasureSpec.getSize(heightSpec) : w * 3 / 4;
            super.onMeasure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(h, View.MeasureSpec.EXACTLY));
        }
    }

    @Override
    protected void onCreateSurfaceView() {
        this.mSurfaceView = new GameActivity.InputEnabledSurfaceView(this);
        this.contentViewId = ViewCompat.generateViewId();
        Runnable openSettings = () -> startActivity(new Intent(this, SettingsActivity.class));

        if (portrait) {
            LinearLayout root = new LinearLayout(this);
            root.setOrientation(LinearLayout.VERTICAL);
            // behind everything: the backdrop around the logos / title (the game view is centred on it then)
            backdrop = new IntroBackdrop(Prefs.introBackdrop(this));
            root.setBackground(backdrop);
            root.setGravity(android.view.Gravity.CENTER_VERTICAL);
            root.setId(this.contentViewId);

            AspectFrameLayout game = new AspectFrameLayout(this);
            game.addView(this.mSurfaceView);
            game.addView(loadingIcon);
            root.addView(game, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));

            touchControls = new TouchControlsView(this, false, openSettings);
            touchControls.setOpenMap(this::openMap);
            touchControls.setZoom(Prefs.zoom(this), this::cycleZoom);
            root.addView(touchControls, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

            this.setContentView(root);
            root.requestFocus();

            // portrait touch menus: the menu scene runs full screen at 256 x (display shape) with no touch panel
            gameFrame = game;
            root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
                int w = r - l, h = b - t;
                if (w <= 0 || h <= w || (w == or - ol && h == ob - ot) || Prefs.classicMenus(this))
                    return; // classic menus: the menu scene keeps the game screen and the touch controls
                try { nativeSetMenuScreen(MENU_W, Math.min(800, (MENU_W * h / w) / 16 * 16)); } catch (UnsatisfiedLinkError ignored) {}
            });
            // start full screen (no controls flash before the logos): the engine takes over once it reports
            if (!Prefs.classicMenus(this)) {
                menuStartUntil = android.os.SystemClock.uptimeMillis() + 15000;
                setMenuMode(SCREEN_INTRO);
                backdrop.holdBlack(); // the fade starts with the logos
            }
            menuPoll.removeCallbacks(menuPollTask);
            menuPoll.post(menuPollTask);
        } else {
            FrameLayout frameLayout = new FrameLayout(this);
            frameLayout.setId(this.contentViewId);
            frameLayout.addView(this.mSurfaceView);
            frameLayout.addView(loadingIcon);
            touchControls = new TouchControlsView(this, true, openSettings);
            touchControls.setOpenMap(this::openMap);
            touchControls.setZoom(Prefs.zoom(this), this::cycleZoom);
            frameLayout.addView(touchControls);
            this.setContentView(frameLayout);
            frameLayout.requestFocus();
        }
        this.mSurfaceView.getHolder().addCallback(this);
        ViewCompat.setOnApplyWindowInsetsListener(this.mSurfaceView, this);
    }

    // ---- portrait touch menus: switch the layout when the engine enters / leaves the menu scene
    private static final int MENU_W = 320;
    private static final int TOUCHPAD_B = 1 << 5, TOUCHPAD_START = 1 << 8; // TouchPadInputDevice.hpp
    private AspectFrameLayout gameFrame;
    private boolean menuMode;
    private static final int SCREEN_GAME = 0, SCREEN_MENU = 1, SCREEN_INTRO = 2, SCREEN_INTRO_VIDEO = 3; // nativeMenuActive()
    private boolean videoPlaying;
    private int screenState = SCREEN_GAME;
    private IntroBackdrop backdrop;
    private long menuStartUntil; // start-up: stay full screen until the engine reports (or this time passes)
    private final android.os.Handler menuPoll = new android.os.Handler(android.os.Looper.getMainLooper());
    private final Runnable menuPollTask = new Runnable() {
        @Override
        public void run() {
            int state = SCREEN_GAME;
            try { state = nativeMenuActive(); } catch (UnsatisfiedLinkError ignored) {}
            boolean video = state == SCREEN_INTRO_VIDEO; // the intro video: the bars go black and fade in again
            if (video) {
                state = SCREEN_INTRO;
                if (!videoPlaying && backdrop != null)
                    backdrop.startFade();
            }
            videoPlaying = video;
            if (state != SCREEN_GAME) {
                // the engine has reported a full screen scene: follow it from now on. The logos start now (the
                // launch splash hid the black so far), so the backdrop's black-then-fade starts over here
                if (menuStartUntil != 0 && state == SCREEN_INTRO && backdrop != null)
                    backdrop.startFade();
                menuStartUntil = 0;
            }
            else if (menuStartUntil != 0 && android.os.SystemClock.uptimeMillis() < menuStartUntil)
                state = SCREEN_INTRO; // still starting up (the logos come first)
            if (state != screenState)
                setMenuMode(state);
            menuPoll.postDelayed(this, 100);
        }
    };

    // portrait touch menus (#9): a map button in the top corner opens the level maps (every act)
    private android.widget.TextView menuMapButton;

    private void showMenuMapButton(boolean on) {
        if (on && menuMapButton == null) {
            android.widget.TextView b = new android.widget.TextView(this);
            b.setText("MAP");
            b.setTextColor(0xFFFFFFFF);
            b.setTextSize(12);
            b.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
            b.setGravity(android.view.Gravity.CENTER);
            android.graphics.drawable.GradientDrawable bg = new android.graphics.drawable.GradientDrawable();
            bg.setColor(0xB0202030);
            bg.setCornerRadius(dpx(18));
            bg.setStroke(dpx(1), 0x80FFFFFF);
            b.setBackground(bg);
            b.setOnClickListener(v -> openMap());
            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(dpx(56), dpx(36), android.view.Gravity.TOP | android.view.Gravity.END);
            ((android.view.ViewGroup) getWindow().getDecorView()).addView(b, lp);
            b.setOnApplyWindowInsetsListener((v, insets) -> {
                int top = insets.getSystemWindowInsetTop();
                FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) v.getLayoutParams();
                p.topMargin = top + dpx(6);
                p.rightMargin = dpx(8);
                v.setLayoutParams(p);
                return insets;
            });
            b.requestApplyInsets();
            menuMapButton = b;
        }
        if (menuMapButton != null)
            menuMapButton.setVisibility(on ? View.VISIBLE : View.GONE);
    }

    private int dpx(float v) { return (int) (v * getResources().getDisplayMetrics().density + 0.5f); }

    private void setMenuMode(int state) {
        showMenuMapButton(state == SCREEN_MENU && gameFrame != null);
        if (state == SCREEN_INTRO && screenState != SCREEN_INTRO && backdrop != null)
            backdrop.startFade();
        screenState = state;
        boolean on = state != SCREEN_GAME; // no touch panel
        menuMode   = on;
        if (gameFrame == null)
            return;
        if (touchControls != null) {
            if (on)
                touchControls.release();
            touchControls.setVisibility(on ? View.GONE : View.VISIBLE);
        }
        gameFrame.full = state == SCREEN_MENU; // the intro keeps the game shape, centred on the backdrop
        gameFrame.requestLayout();
    }

    // Android Back never leaves the app (the back gesture used to send it to the home screen mid-level):
    // in a stage it pauses (START for a moment), anywhere else it is the game's back button (B)
    private void menuBack() {
        boolean level = false;
        try { level = nativeInLevel(); } catch (UnsatisfiedLinkError ignored) {}
        int mask = level ? TOUCHPAD_START : TOUCHPAD_B;
        try { nativeSetTouchPad(mask); } catch (UnsatisfiedLinkError e) { return; }
        menuPoll.postDelayed(() -> { try { nativeSetTouchPad(0); } catch (UnsatisfiedLinkError ignored) {} }, 80);
    }

    @Override
    protected void onPause() {
        if (touchControls != null)
            touchControls.release();
        super.onPause();
    }

    @Override
    protected void onResume() {
        boolean fs = Prefs.fullscreen(this);
        if (fs != fullscreen) {
            fullscreen = fs;
            if (fs)
                getWindow().setFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS, WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
            else
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
        }
        hideSystemUI();
        if (touchControls != null)
            touchControls.reloadPrefs();
        if (touchControls != null)
            touchControls.setZoom(Prefs.zoom(this), this::cycleZoom);
        if (backdrop != null)
            backdrop.setStyle(Prefs.introBackdrop(this)); // changed in settings
        try {
            nativeSetZoom(Prefs.zoomLines(Prefs.zoom(this))); // zoom changed in settings -> apply now
            nativeSetLooseCamera(Prefs.looseCamera(this) ? 1 : 0);
            nativeSetJumpVolume(Prefs.jumpVolume(this));
            nativeSetPocket(Prefs.pocket(this));
        } catch (UnsatisfiedLinkError e) {
            // engine library not loaded yet (first start); Settings.ini already has the zoom
        }
        Prefs.applyZoom(this); // keep Settings.ini in step for the next start
        super.onResume();
    }

    @Override
    protected void onDestroy() {
        menuPoll.removeCallbacks(menuPollTask);
        try {
            if (log != null)
                log.flush();
        } catch (Exception e) {
        }
        super.onDestroy();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        // this is mostly stolen from sdl LOL
        final int pointerCount = event.getPointerCount();
        int action = event.getActionMasked();
        int i = -1;

        switch (action) {
            case MotionEvent.ACTION_MOVE:
                for (i = 0; i < pointerCount; i++) {
                    int finger = event.getPointerId(i);
                    float x = event.getX(i) / mSurfaceView.getWidth();
                    float y = event.getY(i) / mSurfaceView.getHeight();
                    nativeOnTouch(finger, action, x, y);
                }
                break;

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_DOWN:
                i = 0;
                /* fallthrough */
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (i == -1)
                    i = event.getActionIndex();
                int finger = event.getPointerId(i);
                float x = event.getX(i) / mSurfaceView.getWidth();
                float y = event.getY(i) / mSurfaceView.getHeight();
                nativeOnTouch(finger, action, x, y);
            } break;

            case MotionEvent.ACTION_CANCEL:
                for (i = 0; i < pointerCount; i++) {
                    int finger = event.getPointerId(i);
                    float x = event.getX(i) / mSurfaceView.getWidth();
                    float y = event.getY(i) / mSurfaceView.getHeight();
                    nativeOnTouch(finger, MotionEvent.ACTION_UP, x, y);
                }
                break;

            default:
                break;
        }
        return true;
    }

    public void setLoadingIcon(byte[] waitSpinner) throws IOException {
        loadingIcon.loadAnimationFiles(waitSpinner);
    }

    public static native byte[] nativeLoadFile(String file);
    public static native void nativeOnTouch(int fingerID, int action, float x, float y);
    public static native void nativeSetTouchPad(int mask);
    public static native void nativeSetGameSpeed(int speed);
    /** zoom button on the touch controls: next level, applied live and saved */
    private void cycleZoom() {
        int z = (Prefs.zoom(this) + 1) % 3;
        Prefs.get(this).edit().putInt("zoom", z).apply();
        try { nativeSetZoom(Prefs.zoomLines(z)); } catch (UnsatisfiedLinkError ignored) {}
        Prefs.applyZoom(this);
        if (touchControls != null) touchControls.setZoom(z, this::cycleZoom);
    }

    public static native void nativeSetZoom(int lines);
    public static native void nativeSetPocket(int mode); // the pocket for a second shield: 0 off, 1 same zone, 2 all zones
    public static native int nativePocketHeld();         // the shield in it: 0 none, 1 blue, 2 bubble, 3 fire, 4 lightning
    public static native void nativeUsePocket();
    public static native void nativeSetLooseCamera(int on);
    /** jump sound volume in percent (100 = the game's own), live */
    public static native void nativeSetJumpVolume(int percent);
    /** global music / sound effect volume in percent (0-100), live; the jump volume sits on top of the sound effect volume */
    public static native void nativeSetMusicVolume(int percent);
    /** the live collected chaos emeralds, bit i = emerald i (the active save, or the no-save game) */
    public static native int nativeGetEmeralds();
    /** sidekick flight assist off (the AI Tails does not fly or carry), live mid-act; the stock fly-in return stays */
    public static native void nativeSetNoFlightAssist(boolean on);
    public static native void nativeSetSfxVolume(int percent);
    public static native void nativeSetMenuScreen(int w, int h);
    public static native int nativeMenuActive(); // 0 level, 1 menu, 2 logos / title, 3 title video
    public static native boolean nativeInLevel();
    public static native boolean nativeMenuTouch(); // the menu or title scene is up (landscape: taps off the controls go to it)
    public static native boolean nativeMapPause(boolean pause);
    public static native String nativeMapInfo();
    public static native void nativeMapRender(int layer, int px, int py, int w, int h, int shift, int[] out);
    public static native boolean nativeMapSprite(int slot, int[] out, int[] meta);
    public static native void nativeMapBackdrop(int camX, int camY, int w, int h, int[] out);
    public static native void nativeMapPlayer(int[] out);
    public static native boolean nativeMapAvailable();
    // level maps from the menus (#9): every act, loaded frozen one at a time, then back to the menu
    public static native String nativeMapScenes();
    public static native void nativeMapLoad(int category, int pos);
    public static native int nativeMapStatus(); // 1 = the act is loaded and parked
    public static native void nativeMapCurrent(int[] out); // {category, pos} of the running scene
    public static native void nativeMapReturn(int category, int pos);

    // ---- in-game map overlay
    private MapOverlayView mapOverlay;

    private void openMap() {
        if (mapOverlay != null)
            return;
        if (touchControls != null)
            touchControls.release();
        // in an act: its map; in the menus (#9): browse every act's map, back to the menu on close
        boolean inAct = false;
        try { inAct = nativeMapAvailable(); } catch (UnsatisfiedLinkError ignored) {}
        mapOverlay = new MapOverlayView(this, () -> mapOverlay = null, !inAct);
        ((android.view.ViewGroup) getWindow().getDecorView()).addView(mapOverlay,
                new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        mapOverlay.requestFocus();
        mapOverlay.requestApplyInsets();
    }

    // Back closes the map. GameActivity forwards keys to native code first, so catch it here.
    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        if (mapOverlay != null && e.getKeyCode() == android.view.KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP)
                mapOverlay.close();
            return true;
        }
        if (e.getKeyCode() == android.view.KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP)
                menuBack();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public void onBackPressed() {
        if (mapOverlay != null) {
            mapOverlay.close();
            return;
        }
        menuBack();
    }

    // ---- file access for the engine (paths are relative to baseDir) ---------------------------

    private static File resolve(byte[] path) {
        return new File(baseDir, new String(path));
    }

    public int getFD(byte[] file, byte mode) {
        File f = resolve(file);
        try {
            int pfdMode;
            switch (mode) {
                case 'r':
                    if (!f.isFile())
                        return 0;
                    pfdMode = ParcelFileDescriptor.MODE_READ_ONLY;
                    break;
                case 'a':
                    pfdMode = ParcelFileDescriptor.MODE_WRITE_ONLY | ParcelFileDescriptor.MODE_CREATE | ParcelFileDescriptor.MODE_APPEND;
                    break;
                default:
                    pfdMode = ParcelFileDescriptor.MODE_WRITE_ONLY | ParcelFileDescriptor.MODE_CREATE | ParcelFileDescriptor.MODE_TRUNCATE;
                    break;
            }
            if (mode != 'r') {
                File parent = f.getParentFile();
                if (parent != null && !parent.exists())
                    parent.mkdirs();
            }
            return ParcelFileDescriptor.open(f, pfdMode).detachFd();
        } catch (Exception e) {
            Log.w("RSDKv5-J", "getFD failed for " + f + ": " + e);
            return 0;
        }
    }

    public void writeLog(byte[] array, int as) {
        Log.println(as, "RSDKv5", new String(array));
        try {
            if (log != null) {
                log.write(array);
                log.flush();
            }
        } catch (Exception e) {
        }
    }

    public boolean fsExists(byte[] path) {
        return resolve(path).exists();
    }

    public boolean fsIsDir(byte[] path) {
        return resolve(path).isDirectory();
    }

    public String[] fsDirIter(byte[] path) {
        File dir = resolve(path);
        File[] children = dir.listFiles();
        if (children == null)
            return new String[0];
        List<String> out = new ArrayList<>();
        String prefix = new String(path);
        for (File c : children) {
            if (c.isDirectory())
                out.add(prefix + "/" + c.getName());
        }
        return out.toArray(new String[0]);
    }

    /** Recursive file walk; returns one path (relative to baseDir) per call, null when done. */
    private static final HashMap<String, ArrayDeque<String>> walks = new HashMap<>();

    public String fsRecurseIter(byte[] path) {
        String key = new String(path);
        ArrayDeque<String> queue = walks.get(key);
        if (queue == null) {
            queue = new ArrayDeque<>();
            collect(resolve(path), key, queue);
            walks.put(key, queue);
        }
        String next = queue.poll();
        if (next == null)
            walks.remove(key);
        return next;
    }

    private static void collect(File dir, String rel, ArrayDeque<String> out) {
        File[] children = dir.listFiles();
        if (children == null)
            return;
        for (File c : children) {
            String r = rel + "/" + c.getName();
            if (c.isDirectory())
                collect(c, r, out);
            else
                out.add(r);
        }
    }

    public void showLoadingIcon() {
        loadingIcon.show();
    }

    public void hideLoadingIcon() {
        loadingIcon.hide();
    }
}
