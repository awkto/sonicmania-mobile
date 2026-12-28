// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import java.io.*;
import java.util.*;

final class ModRules {
    static final String[] DIRS = {"Sprites","Stages","Music","SoundFX","Strings","Palettes","Game","Images","Videos","Meshes","Shaders","Objects","Fonts"};
    static String safe(String path) throws IOException {
        String p = path.replace('\\','/');
        while (p.startsWith("./")) p = p.substring(2);
        String[] parts = p.split("/", -1);
        if (p.length()>480 || parts.length>24 || p.contains(":") || p.matches("(?s).*\\p{Cntrl}.*"))
            throw new IOException("Unsafe file path.");
        for (String s:parts) if (s.isEmpty() || s.equals(".") || s.equals("..")) throw new IOException("Unsafe file path.");
        return p;
    }

    static boolean archive(byte[] h, int n) throws IOException {
        String s = new String(h,0,n,"ISO-8859-1");
        if (s.startsWith("RSDKv")) throw new IOException("This is the game file, not a mod. Use the first screen to import it.");
        if (s.startsWith("Rar!")) {
            if (n>10 && (h[6]==0 ? (h[10]&1)!=0 : n>16 && h[13]==1 && (h[(h[14]&1)!=0?16:15]&1)!=0))
                throw new IOException("Multi-part archive. Use a single archive.");
            return true;
        }
        return s.startsWith("PK\003\004") || s.startsWith("PK\005\006") || s.startsWith("7z\274\257\047\034")
            || s.startsWith("BZh") || s.startsWith("\037\213") || s.startsWith("\3757zXZ") || s.startsWith("ustar",257);
    }

    static String kind(File file) throws IOException {
        try(InputStream in = new FileInputStream(file)) {
            byte[] h = new byte[512];
            return archive(h,Math.max(0,in.read(h))) ? "archive" : "raw";
        }
    }

    static String[] places(String name) throws IOException {
        String lower = name.toLowerCase(Locale.ROOT);
        if (lower.endsWith(".so") || lower.endsWith(".dll"))
            throw new IOException("A library alone is not a mod. Choose the folder containing mod.ini. Windows DLLs cannot run here.");
        if (lower.endsWith(".gif")) return new String[]{"Sprites","Stages","Images"};
        if (lower.endsWith(".ogg") || lower.endsWith(".wav")) return new String[]{"Music","SoundFX"};
        return DIRS;
    }

    static Map<String,String> read(File f) throws IOException {
        if (!f.isFile() || f.length()>65536) throw new IOException("Missing or oversized mod.ini.");
        Map<String,String> map = new LinkedHashMap<>();
        try(BufferedReader r=new BufferedReader(new InputStreamReader(new FileInputStream(f),"UTF-8"))) {
            for(String line;(line=r.readLine())!=null;) {
                line=line.trim();
                if (line.isEmpty() || line.startsWith(";") || line.startsWith("#")) continue;
                if (line.startsWith("[") && line.endsWith("]")) continue;
                int i=line.indexOf('=');
                if(i<=0 || line.length()>900 || line.indexOf(0)>=0) throw new IOException("Damaged mod.ini.");
                map.put(line.substring(0,i).trim().toLowerCase(Locale.ROOT),line.substring(i+1).trim().replaceAll("^\"|\"$",""));
            }
        }
        if (map.isEmpty() && !f.getName().equals("modconfig.ini")) throw new IOException("Empty mod.ini.");
        return map;
    }
}
