// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.Context;
import android.util.AtomicFile;
import java.io.*;
import java.util.*;

final class ModStore {
    final File root;
    private final AtomicFile config;
    final List<Mod> mods = new ArrayList<>();

    static final class Mod {
        final File dir;
        final String id,name,author,version,description,identity;
        final List<String> files=new ArrayList<>();
        final Set<String> data=new HashSet<>();
        String problem="", partial="", conflict="", reason="";
        long size;
        boolean enabled, code;
        Mod(File dir,boolean enabled) {
            this.dir=dir;
            this.enabled=enabled;
            id=dir.getName();
            Map<String,String> ini=Collections.emptyMap();
            try {
                if(!dir.isDirectory()) throw new IOException("The folder is missing.");
                ini=ModRules.read(new File(dir,"mod.ini"));
            } catch(IOException e) { problem=dir.isDirectory()?"Cannot read mod.ini. Check its name and settings.":"The mod folder is missing."; }
            name=value(ini,"name",value(ini,"modid","Unnamed mod"));
            author=value(ini,"author","Unknown author");
            version=value(ini,"version","1.0");
            description=value(ini,"description","");
            identity=value(ini,"modid",name).toLowerCase(Locale.ROOT);
            scan(dir,"");
            String logic=value(ini,"logicfile","");
            code=!logic.isEmpty();
            boolean windows=ini.containsKey("dllfile"), scripts=false;
            for(String path:files) {
                String f=path.toLowerCase(Locale.ROOT);
                windows |= f.endsWith(".dll");
                scripts |= f.endsWith(".lua") || f.endsWith(".rsdk") || f.startsWith("data/scripts/") || f.startsWith("scripts/");
            }
            String target=value(ini,"forceversion","0");
            if(target.equals("0")) target=value(ini,"targetversion","5");
            if(problem.isEmpty() && (target.equals("3") || target.equals("4"))) problem="This mod is for another Sonic game, not for Mania.";
            boolean noLibrary=false;
            if(problem.isEmpty() && code) {
                for(String token:logic.split(",",-1)) {
                    String base=token.trim().replaceFirst("\\.so$","");
                    try {
                        ModRules.safe(base);
                        File lib=library(dir,base);
                        if(lib==null) {
                            if(data.isEmpty()) throw new IOException(windows?"It is a Windows mod. Its code (.dll) cannot run on Android.":"Its code for Android is missing.");
                            noLibrary=true; // the engine skips it and loads the rest
                            continue;
                        }
                        ElfCheck.validate(lib);
                    } catch(IOException e) { problem=e.getMessage(); break; }
                }
            }
            windows &= !code || noLibrary; // with an Android library next to it the .dll is only for the PC
            if(problem.isEmpty() && (windows||scripts||noLibrary)) {
                partial=windows?"Its code is for Windows and cannot run here.":noLibrary?"Its code for Android is missing.":"";
                if(scripts) partial+=(partial.isEmpty()?"":" ")+"Its scripts cannot run here.";
                if(data.isEmpty() && !code) { problem=partial; partial=""; }
            }
            if(problem.isEmpty() && !code && data.isEmpty()) problem="No game files or Android code found.";
        }
        private void scan(File folder,String prefix) {
            for(File f:children(folder)) {
                String path=prefix+f.getName();
                if(path.getBytes(java.nio.charset.StandardCharsets.UTF_8).length>200) problem="A file path is too long.";
                if(f.isDirectory()) scan(f,path+"/");
                else {
                    files.add(path);
                    size+=f.length();
                    String lower=path.toLowerCase(Locale.ROOT);
                    if(lower.startsWith("data/") && !lower.startsWith("data/scripts/")) data.add(lower);
                }
            }
        }
        private static File library(File dir,String base) {
            String folder=base.substring(0,base.lastIndexOf('/')+1);
            String name=base.substring(folder.length());
            for(String prefix:new String[]{"lib",""})
                for(String abi:new String[]{"arm64-v8a/","lib/arm64-v8a/","libs/arm64-v8a/",""}) {
                    File file=new File(dir,abi+folder+prefix+name+".so");
                    if(file.isFile()) return file;
                }
            return null;
        }
        String status() {
            if(!reason.isEmpty()) return "Off · Problem: "+reason;
            if(!problem.isEmpty()) return "Problem: "+problem;
            return (enabled?"On":"Off")+(partial.isEmpty()?"":" · Only the art, sound and level files are used. "+partial);
        }
        String details() {
            return name+" · "+version+"\n"+author+"\n"+description+"\n"+status()+"\n"+conflict+"\n"
                +(code?"Native code":"Art and levels")+" · "+files.size()+" files · "+(size<1<<20?Math.max(1,size>>10)+" KB":(size>>20)+" MB");
        }
    }
    static String value(Map<String,String> m,String key,String fallback) {
        return m.containsKey(key)?m.get(key):fallback;
    }
    ModStore(Context c) {
        root=new File(Prefs.gameDir(c),"mods");
        root.mkdirs();
        config=new AtomicFile(new File(root,"modconfig.ini"));
    }
    static String text(File f) {
        try(BufferedReader r=new BufferedReader(new FileReader(f))) {
            String s=r.readLine(); return s==null?"":s;
        } catch(IOException e) { return ""; }
    }
    static void write(File f,String s) throws IOException {
        try(Writer w=new FileWriter(f)) { w.write(s); }
    }
    File state(String key) { return new File(root.getParentFile(),key); }
    void change(Mod mod,boolean on,String reason) throws IOException {
        if(on && !mod.problem.isEmpty()) throw new IOException(mod.name+" cannot be turned on. "+mod.problem);
        mod.enabled=on;
        mod.reason=reason;
        write(state("reason-"+mod.id),reason);
        if(on) write(state("latest"),mod.id);
    }
    /** what an import left behind when the app was closed in the middle of it */
    void tidy() {
        for(File f:children(root.getParentFile()))
            if((f.getName().startsWith("stage-") || f.getName().startsWith("removed-")) && System.currentTimeMillis()-f.lastModified()>3600000L) clean(f);
    }
    void load() throws IOException {
        mods.clear();
        if(!config.getBaseFile().exists() && !state("mods/modconfig.ini.bak").exists()) return;
        config.openRead().close();
        Map<String,Mod> winners=new HashMap<>();
        for(Map.Entry<String,String> e:ModRules.read(config.getBaseFile()).entrySet()) {
            if(!e.getKey().matches("m[0-9a-f]{16}")) continue;
            Mod m=new Mod(new File(root,e.getKey()),e.getValue().equalsIgnoreCase("y"));
            m.reason=text(state("reason-"+m.id));
            if(!m.reason.isEmpty()) m.enabled=false;
            mods.add(m);
            if(m.enabled) for(String file:m.data) {
                Mod first=winners.get(file);
                if(first==null) winners.put(file,m);
                else {
                    String warning=first.name+" wins over "+m.name+" for "+file+". Move a mod up to give it priority.";
                    m.conflict=first.conflict=warning;
                }
            }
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

    static File[] children(File dir) {
        File[] files = dir.listFiles();
        return files == null ? new File[0] : files;
    }

    static void clean(File dir) {
        try { if(android.system.OsConstants.S_ISLNK(android.system.Os.lstat(dir.getPath()).st_mode)) { dir.delete(); return; } }
        catch(android.system.ErrnoException e) { return; }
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

    void install(Map<File,Mod> selected,File staging) throws IOException {
        Map<File,File> backups=new LinkedHashMap<>();
        List<File> added=new ArrayList<>();
        try {
            for(Map.Entry<File,Mod> e:selected.entrySet()) {
                Mod old=e.getValue();
                File dest=old==null?new File(root,"m"+UUID.randomUUID().toString().replace("-","").substring(0,16)):old.dir;
                if(old!=null && dest.exists()) {
                    File backup=new File(staging,"previous-"+old.id);
                    ImportJob.move(dest,backup);
                    backups.put(dest,backup);
                }
                ImportJob.move(e.getKey(),dest);
                added.add(dest);
                Mod fresh=new Mod(dest,old!=null && old.enabled);
                // a new mod is on, unless something about it does not work here
                if(old==null) fresh.enabled=fresh.problem.isEmpty() && fresh.partial.isEmpty();
                if(old==null) mods.add(fresh); else mods.set(mods.indexOf(old),fresh);
                write(state("latest"),fresh.id);
            }
            save();
        } catch(IOException e) {
            for(File f:added) clean(f);
            for(Map.Entry<File,File> b:backups.entrySet()) ImportJob.move(b.getValue(),b.getKey());
            throw e;
        }
    }
}
