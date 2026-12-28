// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.widget.SwitchCompat;

/** sonicmania-mobile: small settings page, opened from the gear button on the touch controls. */
public class SettingsActivity extends AppCompatActivity {
    private LinearLayout list;
    private TextView restartNote;
    private TextView dataStatus;
    private ProgressBar progress;
    private boolean startedPortrait;
    private boolean startedClassic;
    private ActivityResultLauncher<String[]> picker;

    private int dp(float v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics());
    }

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        startedPortrait = Prefs.portrait(this);
        startedClassic = Prefs.classicMenus(this);
        picker = registerForActivityResult(new ActivityResultContracts.OpenDocument(), this::onPicked);

        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(Color.rgb(18, 18, 24));
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(dp(20), dp(24), dp(20), dp(24));
        scroll.addView(list);

        heading("Settings");

        // --- orientation
        list.addView(button("Mods", v -> {
            new Recovery(this).clear();
            startActivity(new android.content.Intent(this, ModsActivity.class).addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK | android.content.Intent.FLAG_ACTIVITY_CLEAR_TASK));
            android.os.Process.killProcess(android.os.Process.myPid());
        }));
        section("Screen");
        RadioGroup orient = new RadioGroup(this);
        RadioButton rp = radio("Portrait — 4:3 game on top, controls below", 1);
        RadioButton rl = radio("Landscape — full screen, controls on top", 2);
        orient.addView(rp);
        orient.addView(rl);
        orient.check(startedPortrait ? 1 : 2);
        orient.setOnCheckedChangeListener((g, id) -> {
            Prefs.get(this).edit().putBoolean("portrait", id == 1).apply();
            updateRestartNote();
        });
        list.addView(orient);

        SwitchCompat classic = new SwitchCompat(this);
        classic.setText("Classic menus (the original menus driven by the controls, instead of the full screen touch menus; portrait only)");
        classic.setTextColor(Color.WHITE);
        classic.setChecked(startedClassic);
        classic.setPadding(0, dp(10), 0, dp(10));
        classic.setOnCheckedChangeListener((b, on) -> {
            Prefs.get(this).edit().putBoolean("classicMenus", on).apply();
            updateRestartNote();
        });
        list.addView(classic);

        note("Background around the intro and title screen (portrait)");
        RadioGroup backdropGroup = new RadioGroup(this);
        for (int i = 0; i < IntroBackdrop.NAMES.length; ++i)
            backdropGroup.addView(radio(IntroBackdrop.NAMES[i] + (i == IntroBackdrop.SKY_AND_SEA ? " (default)" : ""), 300 + i));
        backdropGroup.check(300 + Prefs.introBackdrop(this));
        backdropGroup.setOnCheckedChangeListener((g, id) -> Prefs.get(this).edit().putInt("introBackdrop", id - 300).apply());
        list.addView(backdropGroup);

        restartNote = note("");
        Button restart = button("Restart now", v -> {
            finishAffinity();
            new Recovery(this).clear();
            Runtime.getRuntime().exit(0);
        });
        list.addView(restart);
        restartNote.setTag(restart);
        updateRestartNote();

        SwitchCompat fullscreen = new SwitchCompat(this);
        fullscreen.setText("Fullscreen (hide status and navigation bars)");
        fullscreen.setTextColor(Color.WHITE);
        fullscreen.setChecked(Prefs.fullscreen(this));
        fullscreen.setPadding(0, dp(10), 0, dp(10));
        fullscreen.setOnCheckedChangeListener((b, on) -> Prefs.get(this).edit().putBoolean("fullscreen", on).apply());
        list.addView(fullscreen);

        // --- controls
        section("Controls");
        SwitchCompat haptics = new SwitchCompat(this);
        haptics.setText("Vibrate on button press");
        haptics.setTextColor(Color.WHITE);
        haptics.setChecked(Prefs.haptics(this));
        haptics.setOnCheckedChangeListener((b, on) -> Prefs.get(this).edit().putBoolean("haptics", on).apply());
        list.addView(haptics);

        note("Landscape control opacity");
        SeekBar opacity = new SeekBar(this);
        opacity.setMax(100);
        opacity.setProgress(Prefs.overlayOpacity(this));
        opacity.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar s, int p, boolean u) { Prefs.get(SettingsActivity.this).edit().putInt("overlayOpacity", Math.max(10, p)).apply(); }
            public void onStartTrackingTouch(SeekBar s) {}
            public void onStopTrackingTouch(SeekBar s) {}
        });
        list.addView(opacity);

        // --- data
        section("Game data");
        dataStatus = note("");
        updateDataStatus();
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(100);
        progress.setVisibility(View.GONE);
        list.addView(progress);
        list.addView(button("Replace Data.rsdk…", v -> picker.launch(new String[] { "*/*" })));
        note("Game folder (saves, Settings.ini, log.txt):\n" + Prefs.gameDir(this).getAbsolutePath());

        // --- about
        section("About");
        note("Mania Mods " + BuildConfig.VERSION_NAME + " (" + BuildConfig.VERSION_CODE + ")");

        list.addView(button("Back to game", v -> finish()));
        setContentView(scroll);
    }

    private void updateRestartNote() {
        boolean changed = Prefs.portrait(this) != startedPortrait
                || Prefs.classicMenus(this) != startedClassic;
        restartNote.setText(changed ? "Orientation and menu changes apply after a restart. Tap Restart now, then open the app again." : "");
        restartNote.setVisibility(changed ? View.VISIBLE : View.GONE);
        ((View) restartNote.getTag()).setVisibility(changed ? View.VISIBLE : View.GONE);
    }

    private void updateDataStatus() {
        java.io.File f = Prefs.dataFile(this);
        dataStatus.setText(f.isFile() ? String.format("Data.rsdk: %.0f MB", f.length() / 1048576.0) : "Data.rsdk: missing");
    }

    private void onPicked(Uri uri) {
        if (uri == null) return;
        progress.setVisibility(View.VISIBLE);
        dataStatus.setText("Copying…");
        DataImporter.importAsync(this, uri, new DataImporter.Listener() {
            public void onProgress(int p) { progress.setProgress(p); dataStatus.setText("Copying… " + p + "%"); }
            public void onDone(String err) {
                progress.setVisibility(View.GONE);
                if (err != null) dataStatus.setText(err);
                else { updateDataStatus(); dataStatus.append(" — restart the app to use it."); }
            }
        });
    }

    // ---- tiny UI helpers
    private void heading(String t) {
        TextView v = new TextView(this);
        v.setText(t);
        v.setTextSize(24);
        v.setTextColor(Color.WHITE);
        list.addView(v);
    }

    private void section(String t) {
        TextView v = new TextView(this);
        v.setText(t.toUpperCase());
        v.setTextSize(13);
        v.setTextColor(Color.rgb(140, 150, 230));
        v.setPadding(0, dp(22), 0, dp(6));
        list.addView(v);
    }

    private TextView note(String t) {
        TextView v = new TextView(this);
        v.setText(t);
        v.setTextColor(Color.rgb(170, 170, 190));
        v.setPadding(0, dp(6), 0, dp(6));
        list.addView(v);
        return v;
    }

    private RadioButton radio(String t, int id) {
        RadioButton r = new RadioButton(this);
        r.setText(t);
        r.setId(id);
        r.setTextColor(Color.WHITE);
        r.setPadding(dp(4), dp(10), 0, dp(10));
        return r;
    }

    private Button button(String t, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(t);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(52));
        lp.topMargin = dp(8);
        b.setLayoutParams(lp);
        b.setGravity(Gravity.CENTER);
        return b;
    }
}
