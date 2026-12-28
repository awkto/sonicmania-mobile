// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.Context;
import android.net.Uri;
import androidx.documentfile.provider.DocumentFile;
import java.io.*;
import java.util.*;

final class ImportJob {
    static { System.loadLibrary("modimport"); }
    static native String licenses();
    private native void unpack(String path) throws IOException;

    interface Progress { void show(long mb); }
    final File stage;
    final Context context;
    final Progress progress;
    final List<File> choices = new ArrayList<>(), loose = new ArrayList<>();
    volatile boolean cancelled;
    private long total, next;
    private int count;
    private File base, current;
    private OutputStream out;

    ImportJob(Context c, Progress p) {
        context=c; progress=p;
        stage=new File(Prefs.gameDir(c),"stage-"+UUID.randomUUID());
    }
    private void check(long bytes) throws IOException {
        if(cancelled) throw new IOException("Import cancelled.");
        if(bytes<0 || bytes>(4096L<<20)-total || count>40000) throw new IOException("Too large. Limit is 4 GB and 40,000 files.");
        if(bytes+(256L<<20)>stage.getUsableSpace()) throw new IOException("Not enough free space.");
    }

    // Called by the decoder for every entry, including entries in nested archives.
    private void begin(byte[] name,long size) throws IOException {
        open(new File(base,ModRules.safe(new String(name,"UTF-8"))),size);
    }
    private void open(File file,long size) throws IOException {
        ++count;
        check(Math.max(0,size));
        if(!file.getCanonicalPath().startsWith(stage.getCanonicalPath()+"/")) throw new IOException("Unsafe path.");
        file.getParentFile().mkdirs();
        if(!file.createNewFile()) throw new IOException("Duplicate file in archive.");
        current=file;
        out=new FileOutputStream(file);
    }
    private void chunk(byte[] data,int n) throws IOException {
        check(n);
        if(n==0) {
            out.close(); out=null;
            if(current.getName().equalsIgnoreCase("Data.rsdk")) throw new IOException("This is the game file, not a mod.");
            ModRules.kind(current);
        } else {
            out.write(data,0,n);
            total+=n;
            if(total>=next) { progress.show(total>>20); next=total+262144; }
        }
    }
    private void copy(DocumentFile doc,File parent,int depth) throws IOException {
        if(doc==null || doc.getName()==null || depth>24) throw new IOException("Cannot read selection.");
        File file=new File(parent,ModRules.safe(doc.getName()));
        if(doc.isDirectory()) {
            ++count; check(0);
            for(DocumentFile child:doc.listFiles()) copy(child,file,depth+1);
            return;
        }
        try(InputStream in=context.getContentResolver().openInputStream(doc.getUri())) {
            if(in==null) throw new IOException("Cannot open file.");
            open(file,doc.length());
            byte[] buf=new byte[32768];
            for(int n;(n=in.read(buf))!=-1;) chunk(buf,n);
            chunk(buf,0);
        }
    }
    private void expand(File file,int depth) throws IOException {
        if(depth>1) throw new IOException("More than one nested archive.");
        base=new File(stage,"archive-"+count);
        File dest=base;
        // Check the end record too. A streaming ZIP decoder may accept a truncated archive.
        try(RandomAccessFile in=new RandomAccessFile(file,"r")) {
            if(in.length()>=4 && in.readInt()==0x504b0304) {
                try(java.util.zip.ZipFile zip=new java.util.zip.ZipFile(file)) {
                    if(zip.size()>40000) throw new IOException("Too many files.");
                } catch(java.util.zip.ZipException e) {
                    String s=String.valueOf(e.getMessage()).toLowerCase(Locale.ROOT);
                    throw new IOException(s.contains("encrypt")?"Password-protected archive.":"Damaged ZIP or unsafe entry.");
                }
            }
        }
        unpack(file.getAbsolutePath());
        file.delete(); // a copy: a big mod does not need the space twice
        find(dest,depth,file.getName().replaceFirst("\\.[^.]+$",""));
    }
    private static File child(File dir,String name) {
        for(File f:ModStore.children(dir)) if(f.getName().equalsIgnoreCase(name)) return f;
        return null;
    }
    private void find(File dir,int depth,String label) throws IOException {
        check(0);
        File ini=child(dir,"mod.ini");
        if(ini!=null) {
            if(!ini.getName().equals("mod.ini")) move(ini,new File(dir,"mod.ini"));
            ModRules.repair(new File(dir,"mod.ini"));
            choices.add(dir);
            return;
        }
        File data=child(dir,"Data");
        if(data!=null && data.isDirectory()) {
            if(child(data,"Game")!=null && child(child(data,"Game"),"GameConfig.bin")!=null
                    && child(data,"Stages")!=null && child(data,"Sprites")!=null)
                throw new IOException("This looks like the whole game, not a mod.");
            if(!data.getName().equals("Data")) move(data,new File(dir,"Data"));
            generated(dir,label);
            return;
        }
        for(File f:ModStore.children(dir)) {
            if(f.getName().startsWith(".") || f.getName().equals("__MACOSX")) continue;
            if(f.isDirectory()) {
                boolean known=false;
                for(String d:ModRules.DIRS) if(f.getName().equalsIgnoreCase(d) && child(f,"mod.ini")==null) {
                    File raw=new File(stage,"raw-"+choices.size());
                    move(f,new File(raw,"Data/"+d));
                    generated(raw,label); known=true; break;
                }
                if(!known) find(f,depth,f.getName());
            } else if(ModRules.kind(f).equals("archive")) expand(f,depth+1);
            else if(f.getName().matches("(?i).*\\.(zip|rar|7z|tar|tgz|xz|gz|bz2)$")) throw new IOException("Damaged archive.");
            else if(ModRules.gameFile(f.getName()) || (depth<0 && f.getName().endsWith(".txt"))) loose.add(f);
        }
    }

    void scan(List<Uri> uris,boolean tree) throws IOException {
        if(!stage.mkdir()) throw new IOException("Cannot create import folder.");
        File input=new File(stage,"input");
        try {
            for(Uri u:uris) {
                if(!"content".equals(u.getScheme())) throw new IOException("Choose files with the system picker.");
                copy(tree?DocumentFile.fromTreeUri(context,u):DocumentFile.fromSingleUri(context,u),input,0);
            }
            find(input,-1,"My mod");
            // next to a mod in an archive or folder: a picture of it or the like, nothing to ask about
            if(!choices.isEmpty()) for(Iterator<File> i=loose.iterator();i.hasNext();) if(!input.equals(i.next().getParentFile())) i.remove();
            if(choices.isEmpty() && loose.isEmpty()) throw new IOException("No mod files found.");
            for(File f:loose) ModRules.places(f.getName());
        } finally { if(out!=null) out.close(); }
    }
    void place(File file,String path) throws IOException {
        File raw=new File(stage,"loose");
        move(file,new File(raw,"Data/"+ModRules.safe(path)));
        if(!choices.contains(raw)) generated(raw,file.getName());
        loose.remove(file);
    }
    private void generated(File dir,String name) throws IOException {
        try(Writer w=new OutputStreamWriter(new FileOutputStream(new File(dir,"mod.ini")),"UTF-8")) {
            w.write("Name="+name.replaceAll("[;#]"," ")+"\nVersion=1\n");
        }
        choices.add(dir);
    }
    static void move(File src,File dest) throws IOException {
        dest.getParentFile().mkdirs();
        if(dest.exists() || !src.renameTo(dest)) throw new IOException("Cannot move files. Check free space or duplicate names.");
    }
}
