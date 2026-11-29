// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.app.Activity;
import android.net.Uri;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/** sonicmania-mobile: copies a user-picked Data.rsdk into the app-managed game folder. */
public final class DataImporter {
    public interface Listener {
        void onProgress(int percent);
        void onDone(String error); // null on success
    }

    private DataImporter() {}

    public static void importAsync(Activity act, Uri uri, Listener l) {
        new Thread(() -> {
            String err = null;
            File dest = Prefs.dataFile(act);
            File tmp = new File(dest.getPath() + ".part");
            try {
                long total = -1;
                try (android.content.res.AssetFileDescriptor afd = act.getContentResolver().openAssetFileDescriptor(uri, "r")) {
                    if (afd != null) total = afd.getLength();
                } catch (Exception ignored) {}
                try (InputStream in = act.getContentResolver().openInputStream(uri);
                     OutputStream out = new FileOutputStream(tmp)) {
                    if (in == null) throw new Exception("Could not open the file.");
                    byte[] buf = new byte[1 << 20];
                    long done = 0;
                    int n, lastPct = -1;
                    boolean first = true;
                    while ((n = in.read(buf)) > 0) {
                        if (first) {
                            first = false;
                            if (n < 6 || !new String(buf, 0, 6, "US-ASCII").equals("RSDKv5"))
                                throw new Exception("That file is not an RSDKv5 Data.rsdk.");
                        }
                        out.write(buf, 0, n);
                        done += n;
                        if (total > 0) {
                            int pct = (int) (done * 100 / total);
                            if (pct != lastPct) {
                                lastPct = pct;
                                final int p = pct;
                                act.runOnUiThread(() -> l.onProgress(p));
                            }
                        }
                    }
                }
                if (dest.exists() && !dest.delete()) throw new Exception("Could not replace the old Data.rsdk.");
                if (!tmp.renameTo(dest)) throw new Exception("Could not move the copied file into place.");
            } catch (Exception e) {
                tmp.delete();
                err = e.getMessage() != null ? e.getMessage() : e.toString();
            }
            final String fErr = err;
            act.runOnUiThread(() -> l.onDone(fErr));
        }).start();
    }
}
