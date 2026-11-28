package org.rems.rsdkv5;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;

/** sonicmania-mobile: settings + the app-managed game folder. */
public final class Prefs {
    private Prefs() {}

    public static SharedPreferences get(Context c) {
        return c.getSharedPreferences("settings", Context.MODE_PRIVATE);
    }

    /** Game folder: Android/data/<package>/files/game (visible over USB, no permissions needed). */
    public static File gameDir(Context c) {
        File base = c.getExternalFilesDir(null);
        if (base == null)
            base = c.getFilesDir();
        File dir = new File(base, "game");
        if (!dir.exists())
            dir.mkdirs();
        return dir;
    }

    public static File dataFile(Context c) {
        return new File(gameDir(c), "Data.rsdk");
    }

    public static boolean hasData(Context c) {
        File f = dataFile(c);
        return f.isFile() && f.length() > 1024 * 1024;
    }

    public static boolean portrait(Context c) { return get(c).getBoolean("portrait", true); }
    public static boolean haptics(Context c) { return get(c).getBoolean("haptics", true); }
    public static int overlayOpacity(Context c) { return get(c).getInt("overlayOpacity", 45); }
    public static int ffSpeed(Context c) { return get(c).getInt("ffSpeed", 3); }
    public static boolean fullscreen(Context c) { return get(c).getBoolean("fullscreen", true); }
}
