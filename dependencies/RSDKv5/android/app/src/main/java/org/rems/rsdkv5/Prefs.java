// SPDX-License-Identifier: MIT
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
    /** Camera follows the player less tightly up and down (more so when zoomed out). */
    public static boolean looseCamera(Context c) { return get(c).getBoolean("looseCamera", false); }
    public static int overlayOpacity(Context c) { return get(c).getInt("overlayOpacity", 45); }
    public static int ffSpeed(Context c) { return get(c).getInt("ffSpeed", 3); }
    public static boolean fullscreen(Context c) { return get(c).getBoolean("fullscreen", true); }
    /** 0 = original 240 lines, 1 = 288, 2 = 352 (sees more of the level). */
    public static int zoom(Context c) { return get(c).getInt("zoom", 0); }
    public static int zoomLines(int zoom) { return zoom == 1 ? 288 : zoom == 2 ? 352 : 240; }

    /** Write Video:pixHeight for the chosen zoom into Settings.ini before the engine reads it. */
    public static void applyZoom(Context c) {
        File ini = new File(gameDir(c), "Settings.ini");
        String line = "pixHeight=" + zoomLines(zoom(c));
        try {
            String s = ini.isFile() ? new String(java.nio.file.Files.readAllBytes(ini.toPath()), "UTF-8") : "";
            if (s.matches("(?s).*(^|\n)pixHeight=[^\n]*.*"))
                s = s.replaceAll("(^|\n)pixHeight=[^\n]*", "$1" + line);
            else if (s.contains("[Video]"))
                s = s.replaceFirst("\\[Video\\][^\n]*\n?", "[Video]\n" + line + "\n");
            else
                s = s + (s.isEmpty() || s.endsWith("\n") ? "" : "\n") + "[Video]\n" + line + "\n";
            java.nio.file.Files.write(ini.toPath(), s.getBytes("UTF-8"));
        } catch (Exception e) {
            e.printStackTrace();
        }
    }
}
