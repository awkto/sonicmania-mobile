// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.Context;
import android.net.Uri;
import android.util.AtomicFile;
import java.io.*;
import java.util.*;
import java.util.zip.*;

final class ModStore {
    private static final long LIMIT = 512L << 20;
    private final Context context;
    private final File root;
    private final AtomicFile config;
    final List<Mod> mods = new ArrayList<>();

    static final class Mod {
        final File dir;
        final String description;
        boolean enabled;

        Mod(File dir, boolean enabled) throws IOException {
            this.dir = dir;
            this.enabled = enabled;
            Map<String,String> ini = read(new File(dir, "mod.ini"));
            String warning = "";
            if (ini.containsKey("logicfile"))
                warning = "\nNative code • requires compatible Android arm64 libraries";
            if (hasDll(dir) || ini.containsKey("dllfile"))
                warning += "\nWindows DLLs cannot run on Android. Only compatible data or Android code can load.";
            description = value(ini, "name", dir.getName()) + "\n" + value(ini, "author", "Unknown author")
                    + "  •  " + value(ini, "version", "1.0.0") + warning;
        }
    }

    ModStore(Context context) {
        this.context = context;
        root = new File(Prefs.gameDir(context), "mods");
        root.mkdirs();
        config = new AtomicFile(new File(root, "modconfig.ini"));
    }

    private static String value(Map<String,String> m, String key, String fallback) {
        return m.containsKey(key) ? m.get(key) : fallback;
    }

    private static Map<String,String> read(File file) throws IOException {
        Map<String,String> map = new LinkedHashMap<>();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(file), "UTF-8"))) {
            for (String line; (line = r.readLine()) != null;) {
                line = line.trim();
                int split = line.indexOf('=');
                if (split > 0 && !line.startsWith(";") && !line.startsWith("#"))
                    map.put(line.substring(0, split).trim().toLowerCase(Locale.ROOT),
                            line.substring(split + 1).trim().replaceAll("^\"|\"$", ""));
            }
        }
        return map;
    }

    void load() throws IOException {
        mods.clear();
        if (!config.getBaseFile().exists() && !new File(root, "modconfig.ini.bak").exists()) return;
        config.openRead().close(); // recover an interrupted atomic write
        for (Map.Entry<String,String> e : read(config.getBaseFile()).entrySet()) {
            if (!e.getKey().matches("m[0-9a-f]{16}")) continue;
            File dir = new File(root, e.getKey());
            if (dir.isDirectory()) mods.add(new Mod(dir, e.getValue().equalsIgnoreCase("y")));
        }
    }

    void save() throws IOException {
        StringBuilder text = new StringBuilder("[Mods]\n");
        for (Mod mod : mods)
            text.append(mod.dir.getName()).append(mod.enabled ? "=y\n" : "=n\n");
        FileOutputStream stream = config.startWrite();
        try {
            stream.write(text.toString().getBytes("UTF-8"));
            config.finishWrite(stream);
        } catch (IOException e) {
            config.failWrite(stream);
            throw e;
        }
    }

    private static File[] children(File dir) {
        File[] files = dir.listFiles();
        return files == null ? new File[0] : files;
    }

    private static boolean hasDll(File dir) {
        for (File f : children(dir))
            if (f.getName().toLowerCase(Locale.ROOT).endsWith(".dll") || (f.isDirectory() && hasDll(f))) return true;
        return false;
    }

    private static void clean(File dir) {
        if (dir.isDirectory()) for (File f : children(dir)) clean(f);
        dir.delete();
    }

    void remove(Mod mod) throws IOException {
        File retired = new File(root.getParentFile(), "removed-" + mod.dir.getName());
        if (!mod.dir.renameTo(retired)) throw new IOException("Could not remove mod");
        mods.remove(mod);
        try {
            save();
        } catch (IOException e) {
            retired.renameTo(mod.dir);
            throw e;
        }
        clean(retired);
    }

    private static long copy(InputStream in, File file, long remaining, ZipEntry entry) throws IOException {
        if (in == null || !file.createNewFile()) throw new IOException("Missing input or duplicate file");
        CRC32 crc = new CRC32();
        long size = 0;
        try (OutputStream out = new FileOutputStream(file)) {
            byte[] buffer = new byte[32768];
            for (int n; (n = in.read(buffer)) != -1;) {
                size += n;
                if (size > remaining) throw new IOException("Mod exceeds size limit");
                crc.update(buffer, 0, n);
                out.write(buffer, 0, n);
            }
        }
        if (entry != null && (entry.getSize() != size || entry.getCrc() != crc.getValue()))
            throw new IOException("Corrupt ZIP entry");
        return size;
    }

    void install(Uri uri) throws IOException {
        String id = "m" + UUID.randomUUID().toString().replace("-", "").substring(0, 16);
        File staging = new File(root.getParentFile(), "import-" + id);
        if (!staging.mkdir()) throw new IOException("Cannot create staging folder");
        File archive = new File(staging, "mod.zip");
        File content = new File(staging, "content");
        try {
            try (InputStream in = context.getContentResolver().openInputStream(uri)) {
                copy(in, archive, LIMIT, null);
            }
            try (ZipFile zip = new ZipFile(archive)) {
                if (zip.size() > 12000) throw new IOException("Too many files");
                long left = LIMIT;
                Enumeration<? extends ZipEntry> entries = zip.entries();
                while (entries.hasMoreElements()) {
                    ZipEntry e = entries.nextElement();
                    String name = e.getName().replace('\\', '/');
                    String[] parts = name.split("/", -1);
                    if (name.startsWith("/") || name.contains(":") || name.indexOf(0) >= 0
                            || parts.length > 24 || name.getBytes("UTF-8").length > 200)
                        throw new IOException("Invalid ZIP path");
                    for (String part : parts)
                        if (part.equals("..") || part.equals(".")) throw new IOException("Invalid ZIP path");
                    if (e.isDirectory()) continue;
                    File out = new File(content, name);
                    if (!out.getCanonicalPath().startsWith(content.getCanonicalPath() + File.separator))
                        throw new IOException("Invalid ZIP path");
                    out.getParentFile().mkdirs();
                    try (InputStream in = zip.getInputStream(e)) {
                        left -= copy(in, out, left, e);
                    }
                }
            }
            File source = null;
            List<File> candidates = new ArrayList<>();
            candidates.add(content);
            Collections.addAll(candidates, children(content));
            for (File dir : candidates) {
                File ini = new File(dir, "mod.ini");
                if (!ini.isFile()) continue;
                if (source != null || ini.length() > 65536 || read(ini).isEmpty())
                    throw new IOException("Expected one valid mod.ini");
                source = dir;
            }
            if (source == null) throw new IOException("No mod.ini at root or one folder down");
            prepareLogic(source);
            File dest = new File(root, id);
            if (!source.renameTo(dest)) throw new IOException("Cannot install mod");
            try {
                mods.add(new Mod(dest, false));
                save();
            } catch (IOException e) {
                clean(dest);
                throw e;
            }
        } finally {
            clean(staging);
        }
    }

    // Normalize the common ABI subdirectories to the names expected by Link::Open.
    private static void prepareLogic(File dir) throws IOException {
        String logic = read(new File(dir, "mod.ini")).get("logicfile");
        if (logic == null || logic.isEmpty()) return;
        for (String token : logic.split(",")) {
            String base = token.trim().replaceFirst("\\.so$", "");
            if (!base.matches("[a-zA-Z0-9_. +/-]+") || base.contains("..") || base.startsWith("/"))
                throw new IOException("Invalid LogicFile");
            File target = new File(dir, base + ".so");
            for (String prefix : new String[]{"", "arm64-v8a/", "lib/arm64-v8a/", "libs/arm64-v8a/"}) {
                File folder = new File(new File(dir, prefix), base).getParentFile();
                for (String lib : new String[]{"lib", ""}) {
                    File so = new File(folder, lib + target.getName());
                    if (!so.isFile()) continue;
                    if (!prefix.isEmpty() && !target.exists() && !so.renameTo(target))
                        throw new IOException("Cannot stage Android library");
                }
            }
        }
    }
}
