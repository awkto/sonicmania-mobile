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

    public static File gameDir(Context c) {
        File base = c.getFilesDir();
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
    /** the original gamepad-style menus instead of the portrait touch menus (applies at the next start) */
    public static boolean classicMenus(Context c) { return get(c).getBoolean("classicMenus", false); }
    public static int overlayOpacity(Context c) { return get(c).getInt("overlayOpacity", 45); }
    /** what fills the screen around the logos / title in portrait: IntroBackdrop.SKY_AND_SEA (default), MENU_YELLOW, TITLE_BANDS */
    public static int introBackdrop(Context c) { return get(c).getInt("introBackdrop", IntroBackdrop.SKY_AND_SEA); }
    public static boolean fullscreen(Context c) { return get(c).getBoolean("fullscreen", false); } // default off: status + navigation bars stay visible
}
