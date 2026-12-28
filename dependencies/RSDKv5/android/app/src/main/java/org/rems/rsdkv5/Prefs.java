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
    /** Jump sound volume in percent (100, 50 or 20; any 0-100 is accepted); only the jump sound changes. */
    public static int jumpVolume(Context c) { return Math.max(0, Math.min(100, get(c).getInt("jumpVolume", 100))); }
    /** the original gamepad-style menus instead of the portrait touch menus (applies at the next start) */
    public static boolean classicMenus(Context c) { return get(c).getBoolean("classicMenus", false); }
    public static int overlayOpacity(Context c) { return get(c).getInt("overlayOpacity", 45); }
    public static int ffSpeed(Context c) { return get(c).getInt("ffSpeed", 3); }
    /** what fills the screen around the logos / title in portrait: IntroBackdrop.SKY_AND_SEA (default), MENU_YELLOW, TITLE_BANDS */
    public static int introBackdrop(Context c) { return get(c).getInt("introBackdrop", IntroBackdrop.SKY_AND_SEA); }
    public static boolean fullscreen(Context c) { return get(c).getBoolean("fullscreen", false); } // default off: status + navigation bars stay visible
    /** 0 = original 240 lines, 1 = 288, 2 = 352 (sees more of the level). */
    /** The pocket for a second shield: 0 off, 1 kept through the acts of a zone, 2 kept in the next zones too. */
    public static int pocket(Context c) { return get(c).getInt("pocketShield", 0); }

    public static int zoom(Context c) { return get(c).getInt("zoom", 0); }
    public static int zoomLines(int zoom) { return zoom == 1 ? 288 : zoom == 2 ? 352 : 240; }

    /** Plus content (Encore Mode, Mighty & Ray). Read by the engine at start-up. */
    public static boolean plus(Context c) { return get(c).getBoolean("plus", true); }

    /** Write the start-up settings (zoom, Plus) into Settings.ini before the engine reads it. */
    public static void applyZoom(Context c) {
        setIni(c, "Video", "pixHeight", String.valueOf(zoomLines(zoom(c))));
        setIni(c, "Game", "plusContent", plus(c) ? "y" : "n");
        setIni(c, "Audio", "jumpVolume", String.valueOf(jumpVolume(c)));
    }

    private static void setIni(Context c, String section, String key, String value) {
        File ini = new File(gameDir(c), "Settings.ini");
        String line = key + "=" + value;
        try {
            String s = ini.isFile() ? new String(java.nio.file.Files.readAllBytes(ini.toPath()), "UTF-8") : "";
            if (s.matches("(?s).*(^|\n)" + key + "=[^\n]*.*"))
                s = s.replaceAll("(^|\n)" + key + "=[^\n]*", "$1" + line);
            else if (s.contains("[" + section + "]"))
                s = s.replaceFirst("\\[" + section + "\\][^\n]*\n?", "[" + section + "]\n" + line + "\n");
            else
                s = s + (s.isEmpty() || s.endsWith("\n") ? "" : "\n") + "[" + section + "]\n" + line + "\n";
            java.nio.file.Files.write(ini.toPath(), s.getBytes("UTF-8"));
        } catch (Exception e) {
            e.printStackTrace();
        }
    }
}
