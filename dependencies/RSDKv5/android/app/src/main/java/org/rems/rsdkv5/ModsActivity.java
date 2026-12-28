// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.content.*;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.view.*;
import android.widget.*;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts.*;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.widget.SwitchCompat;
import java.io.*;
import java.util.*;

public class ModsActivity extends AppCompatActivity {
    private LinearLayout list;
    private Recovery recovery;
    private ModStore store;
    private ImportJob job;
    private ActivityResultLauncher<String[]> files;
    private ActivityResultLauncher<Uri> folder;
    private final Map<File,ModStore.Mod> selected=new LinkedHashMap<>();
    private final Map<File,String> names=new HashMap<>();
    private static final int WHITE=0xfff5f6ff, LIGHT=0xffbbc1d6, BLUE=0xff96d6ff, GOLD=0xffffce85;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        files=registerForActivityResult(new OpenMultipleDocuments(),uris->scan(uris,false));
        folder=registerForActivityResult(new OpenDocumentTree(),uri->{ if(uri!=null) scan(Collections.singletonList(uri),true); });
        recovery=new Recovery(this);
        store=recovery.store;
        store.tidy();
        ScrollView scroll=new ScrollView(this);
        scroll.setBackgroundColor(0xff121218);
        list=column();
        list.setPadding(dp(18),dp(22),dp(18),dp(28));
        scroll.addView(list);
        setContentView(scroll);
        try {
            store.load();
            ModStore.Mod suspect=recovery.recover();
            render("");
            if(suspect!=null) { recoveryDialog(suspect); return; }
            if(state!=null) return;
            Intent i=getIntent();
            if("play".equals(i.getAction())) { play(); return; }
            List<Uri> inputs=new ArrayList<>();
            if(Intent.ACTION_VIEW.equals(i.getAction()) && i.getData()!=null) inputs.add(i.getData());
            else if(Intent.ACTION_SEND.equals(i.getAction())) {
                Uri u=i.getParcelableExtra(Intent.EXTRA_STREAM);
                if(u!=null) inputs.add(u);
            } else if(Intent.ACTION_SEND_MULTIPLE.equals(i.getAction())) {
                ArrayList<Uri> in=i.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
                if(in!=null) inputs.addAll(in);
            }
            if(!inputs.isEmpty()) scan(inputs,false);
        } catch(Exception e) { error(e); }
    }

    private int dp(int n) { return Math.round(n*getResources().getDisplayMetrics().density); }
    private LinearLayout column() {
        LinearLayout box=new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        return box;
    }
    private TextView label(LinearLayout box,String s,int size,int color) {
        TextView t=new TextView(this);
        t.setText(s); t.setTextSize(size); t.setTextColor(color);
        t.setPadding(0,dp(3),0,dp(4)); box.addView(t);
        return t;
    }
    private Button button(LinearLayout row,String text,Runnable action) {
        Button b=new Button(this);
        b.setAllCaps(false); b.setText(text); b.setTextSize(15); b.setMinWidth(0);
        b.setOnClickListener(v->action.run());
        row.addView(b,new LinearLayout.LayoutParams(0,dp(54),1));
        return b;
    }
    private LinearLayout row(LinearLayout box) {
        LinearLayout r=new LinearLayout(this); box.addView(r); return r;
    }
    private void render(String message) {
        list.removeAllViews();
        label(list,"Mods",29,WHITE);
        LinearLayout tools=row(list);
        button(tools,"Add mod",this::add);
        button(tools,"Play",this::play).setTextColor(0xff125290);
        if(!message.isEmpty()) label(list,message,16,GOLD);
        if(store.mods.isEmpty()) {
            label(list,"Add your first mod",21,WHITE);
            label(list,"Choose files or a folder. You can also share a download with Mania Mods. Turn a mod on here, then tap Play.",16,LIGHT);
            label(list,"ZIP, 7z, RAR 4 and 5, tar, tar.gz, tgz, tar.xz, tar.bz2 and loose files.",15,BLUE);
        } else {
            label(list,"Higher mods win when files overlap. Tap a card for details.",14,LIGHT);
            button(row(list),"Turn all off",this::allOff);
            for(int i=0;i<store.mods.size();i++) card(i);
        }
        label(list,"Use trusted mods only. Code can read or change your saves.",14,LIGHT);
        button(row(list),"Importer licences",()->new AlertDialog.Builder(this).setTitle("libarchive · XZ · bzip2")
                .setMessage(ImportJob.licenses()).setPositiveButton("Done",null).show());
    }
    private void card(int index) {
        ModStore.Mod m=store.mods.get(index);
        LinearLayout box=column();
        box.setPadding(dp(15),dp(10),dp(15),dp(8));
        GradientDrawable bg=new GradientDrawable();
        bg.setCornerRadius(dp(15)); bg.setColor(0xff222431);
        box.setBackground(bg);
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);
        lp.topMargin=dp(12); list.addView(box,lp);
        LinearLayout header=row(box);
        TextView title=label(header,(index+1)+". "+m.name,20,WHITE);
        title.setLayoutParams(new LinearLayout.LayoutParams(0,-2,1));
        SwitchCompat toggle=new SwitchCompat(this);
        toggle.setChecked(m.enabled); toggle.setContentDescription(m.name);
        toggle.setMinHeight(dp(48)); header.addView(toggle);
        toggle.setOnCheckedChangeListener((b,on)->change(()->store.change(m,on,"")));
        label(box,m.author+"  ·  "+m.version,14,LIGHT);
        if(!m.description.isEmpty()) label(box,m.description,15,WHITE).setMaxLines(2);
        label(box,m.status(),15,m.reason.isEmpty() && m.problem.isEmpty()?BLUE:GOLD);
        if(!m.conflict.isEmpty()) label(box,m.conflict,14,GOLD);
        box.setOnClickListener(v->details(m));
        LinearLayout actions=row(box);
        button(actions,"Up",()->move(index,-1)).setEnabled(index>0);
        button(actions,"Down",()->move(index,1)).setEnabled(index+1<store.mods.size());
        button(actions,"Details",()->details(m));
    }
    private void copy(String report) {
        ((ClipboardManager)getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(ClipData.newPlainText("Mods",
            "Mania Mods "+BuildConfig.VERSION_NAME+"\n"+report.replaceAll("(/[^\\s]+)+","[path]")));
        Toast.makeText(this,"Details copied",Toast.LENGTH_SHORT).show();
    }
    private void details(ModStore.Mod m) {
        StringBuilder s=new StringBuilder(m.details()+"\n");
        for(String f:m.files.subList(0,Math.min(200,m.files.size()))) s.append("\n").append(f);
        if(m.files.size()>200) s.append("\n… and ").append(m.files.size()-200).append(" more");
        new AlertDialog.Builder(this).setTitle("Mod details").setMessage(s)
            .setPositiveButton("Done",null).setNeutralButton("Copy details",(d,w)->copy(m.details()))
            .setNegativeButton("Delete",(d,w)->new AlertDialog.Builder(this).setTitle("Delete "+m.name+"?")
                .setMessage("This also deletes saves inside this mod folder.").setNegativeButton("Cancel",null)
                .setPositiveButton("Delete",(x,y)->change(()->store.remove(m))).show()).show();
    }
    interface Action { void apply() throws IOException; }
    private void error(Exception e) {
        try { store.load(); } catch(IOException ignored) {}
        render(e.getMessage()==null?"Could not read the file.":e.getMessage());
    }
    private void change(Action action) {
        try { action.apply(); store.save(); store.load(); render(""); }
        catch(IOException e) { error(e); }
    }
    private void move(int i,int delta) {
        change(()->{
            Collections.swap(store.mods,i,i+delta);
            ModStore.write(store.state("latest"),store.mods.get(i+delta).id);
        });
    }
    private void allOff() { change(()->{ for(ModStore.Mod m:store.mods) m.enabled=false; }); }
    private void recoveryDialog(ModStore.Mod m) {
        new AlertDialog.Builder(this).setTitle("The game stopped while mods were on")
            .setItems(new String[]{"Play without "+m.name+" (turned off)","Turn all mods off","Try again","Choose myself","Copy details"},(d,i)->{
                if(i==0) play();
                if(i==1) allOff();
                if(i==2) { change(()->store.change(m,true,"")); play(); }
                if(i==4) copy(m.details());
            }).show();
    }
    private void play() {
        if(!Prefs.hasData(this)) { startActivity(new Intent(this,Launcher.class)); finish(); return; }
        try {
            store.load();
            StringBuilder warnings=new StringBuilder();
            for(ModStore.Mod m:store.mods) if(m.enabled && !m.problem.isEmpty()) {
                store.change(m,false,m.problem);
                warnings.append(m.name).append(" turned off. ").append(m.problem).append("\n");
            }
            store.save();
            if(warnings.length()>0) {
                render(warnings.toString());
                new AlertDialog.Builder(this).setTitle("Some mods cannot start").setMessage(warnings)
                    .setPositiveButton("Play without them",(d,w)->play()).setNegativeButton("Review",null)
                    .setNeutralButton("Copy details",(d,w)->copy(warnings.toString())).show();
                return;
            }
            recovery.stopGame();
            startActivity(new Intent(this,RSDK.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_CLEAR_TASK));
            finish();
        } catch(IOException e) { error(e); }
    }
    private void add() {
        new AlertDialog.Builder(this).setTitle("Add mod").setItems(new String[]{"From a file","From a folder"},(d,i)->{
            if(i==0) files.launch(new String[]{"*/*"}); else folder.launch(null);
        }).show();
    }
    @Override public void onBackPressed() { if(job!=null) job.cancelled=true; else super.onBackPressed(); }
    private void scan(List<Uri> inputs,boolean tree) {
        if(inputs.isEmpty()) return;
        list.removeAllViews();
        TextView progress=label(list,"Reading files…",19,WHITE);
        list.addView(new ProgressBar(this));
        job=new ImportJob(this,mb->runOnUiThread(()->progress.setText("Reading files · "+mb+" MB")));
        button(row(list),"Cancel",()->job.cancelled=true);
        selected.clear(); names.clear();
        new Thread(()->{
            try { job.scan(inputs,tree); runOnUiThread(this::choose); }
            catch(Exception e) { runOnUiThread(()->{ discard(); error(e); }); }
        }).start();
    }
    private void discard() {
        if(job!=null) ModStore.clean(job.stage);
        job=null; render("");
    }
    private AlertDialog.Builder prompt(String title) {
        return new AlertDialog.Builder(this).setTitle(title).setOnCancelListener(d->discard())
            .setNegativeButton("Cancel",(d,i)->discard());
    }
    private void choose() {
        if(job.cancelled) { discard(); return; }
        if(!job.loose.isEmpty()) {
            File f=job.loose.get(0);
            try {
                String[] paths=ModRules.places(f.getName());
                prompt("Where does "+f.getName()+" go?").setItems(paths,(d,i)->{
                    EditText path=new EditText(this); path.setText(paths[i]+"/"+f.getName());
                    prompt("Path inside Data").setView(path).setPositiveButton("Use path",(x,y)->{
                        try { job.place(f,path.getText().toString()); choose(); }
                        catch(IOException e) { discard(); error(e); }
                    }).show();
                }).show();
            } catch(IOException e) { discard(); error(e); }
            return;
        }
        int n=job.choices.size();
        if(n==1) { next(); return; }
        String[] labels=new String[n]; boolean[] keep=new boolean[n];
        for(int i=0;i<n;i++) { labels[i]=new ModStore.Mod(job.choices.get(i),false).name; keep[i]=true; }
        prompt("Choose mods").setMultiChoiceItems(labels,keep,(d,i,on)->keep[i]=on)
            .setPositiveButton("Add selected",(d,w)->{
                for(int i=n-1;i>=0;i--) if(!keep[i]) job.choices.remove(i);
                next();
            }).show();
    }
    private String added() {
        StringBuilder s=new StringBuilder();
        for(File f:selected.keySet()) s.append(s.length()==0?"Added: ":", ").append(names.get(f));
        for(ModStore.Mod m:store.mods) if(names.containsValue(m.name) && !m.enabled)
            s.append("\n").append(m.name).append(" is off. ").append(m.problem.isEmpty()?m.partial.isEmpty()?"":m.partial+" Turn it on to try the rest.":m.problem);
        return s.toString();
    }
    private void next() {
        while(!job.choices.isEmpty()) {
            File f=job.choices.remove(0);
            ModStore.Mod fresh=new ModStore.Mod(f,false);
            names.put(f,fresh.name);
            for(ModStore.Mod old:store.mods) if(old.identity.equals(fresh.identity) && !selected.containsValue(old)) {
                prompt("Already installed: "+old.name).setMessage("Replacing removes the old folder, including any saves in it.")
                    .setPositiveButton("Replace",(d,w)->{ selected.put(f,old); next(); })
                    .setNeutralButton("Keep both",(d,w)->{ selected.put(f,null); next(); }).show();
                return;
            }
            selected.put(f,null);
        }
        try { store.install(selected,job.stage); store.load(); discard(); render(added()); }
        catch(IOException e) { discard(); error(e); }
    }
}
