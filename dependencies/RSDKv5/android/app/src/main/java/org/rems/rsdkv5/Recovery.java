// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.app.*;
import android.content.Context;
import android.os.Build;
import java.io.*;
import java.util.*;

final class Recovery {
    final ModStore store;
    final Context context;
    Recovery(Context c) { context=c; store=new ModStore(c); }

    void start() {
        try {
            store.load();
            for(ModStore.Mod m:store.mods) if(m.enabled) {
                ModStore.write(store.state("session"),android.os.Process.myPid()+" "+System.currentTimeMillis());
                ModStore.write(store.state("starting"),"yes");
                return;
            }
        } catch(IOException ignored) {}
    }
    void clear() {
        for(String key:new String[]{"loading","starting","session","hang","javaCrash"}) store.state(key).delete();
    }

    /** is the game still there, in the background? */
    boolean running() {
        String pid=ModStore.text(store.state("session")).split(" ")[0];
        List<ActivityManager.RunningAppProcessInfo> all=((ActivityManager)context.getSystemService(Context.ACTIVITY_SERVICE)).getRunningAppProcesses();
        if(all!=null) for(ActivityManager.RunningAppProcessInfo p:all) if(p.processName.endsWith(":game") && String.valueOf(p.pid).equals(pid)) return true;
        return false;
    }

    /** the game is started again with other mods: end the one in the background */
    void stopGame() {
        if(running()) android.os.Process.killProcess(Integer.parseInt(ModStore.text(store.state("session")).split(" ")[0]));
        clear();
    }

    // An old marker alone is not evidence of a crash. Memory pressure, swipes
    // and force-stop all leave files behind too.
    ModStore.Mod recover() throws IOException {
        String[] session=ModStore.text(store.state("session")).split(" ");
        if(session.length!=2 || running()) return null;
        String id=ModStore.text(store.state("loading"));
        boolean crash=store.state("hang").exists() || store.state("javaCrash").exists();
        if(Build.VERSION.SDK_INT>=30) {
            ActivityManager am=(ActivityManager)context.getSystemService(Context.ACTIVITY_SERVICE);
            for(ApplicationExitInfo exit:am.getHistoricalProcessExitReasons(null,Integer.parseInt(session[0]),5)) {
                if(exit.getTimestamp()<Long.parseLong(session[1])) continue;
                int why=exit.getReason();
                crash |= why==ApplicationExitInfo.REASON_CRASH_NATIVE || why==ApplicationExitInfo.REASON_CRASH
                    || why==ApplicationExitInfo.REASON_ANR;
                if(crash && id.isEmpty()) {
                    try(InputStream trace=exit.getTraceInputStream()) {
                        if(trace!=null) {
                            byte[] buf=new byte[8192];
                            String previous="";
                            for(int n,limit=0;limit<2097152 && (n=trace.read(buf))>0;limit+=n) {
                                String block=previous+new String(buf,0,n,"ISO-8859-1");
                                for(ModStore.Mod m:store.mods) if(m.enabled && block.contains("/mods/"+m.id+"/")) id=m.id;
                                if(!id.isEmpty()) break;
                                previous=block.substring(Math.max(0,block.length()-64));
                            }
                        }
                    } catch(IOException ignored) {}
                }
                break;
            }
        }
        else crash |= !id.isEmpty() || store.state("starting").exists();
        boolean hung=store.state("hang").exists();
        clear();
        if(!crash) return null;
        ModStore.Mod suspect=null;
        String latest=ModStore.text(store.state("latest"));
        for(ModStore.Mod m:store.mods) if(m.enabled) {
            if(m.id.equals(id)) { suspect=m; break; }
            if(suspect==null || m.id.equals(latest)) suspect=m;
        }
        if(suspect!=null) {
            store.change(suspect,false,hung?"Stopped responding during startup.":suspect.id.equals(id)?
                "The game stopped while using this mod.":"Possible cause of the last crash. Try it separately.");
            store.save();
        }
        return suspect;
    }
}
