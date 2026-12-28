package org.rems.rsdkv5;

import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;

/**
 * sonicmania-mobile launcher: choose mods before starting the engine.
 */
public class Launcher extends AppCompatActivity {
    private TextView status;
    private ProgressBar progress;
    private Button pick;
    private ActivityResultLauncher<String[]> picker;

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // the game is still running below this screen: back to it
        if (!isTaskRoot() && Intent.ACTION_MAIN.equals(getIntent().getAction()) && new Recovery(this).running()) {
            finish();
            return;
        }
        if (new ModStore(this).state("session").exists()) {
            startActivity(new Intent(this, ModsActivity.class));
            finish();
            return;
        }


        picker = registerForActivityResult(new ActivityResultContracts.OpenDocument(), this::onPicked);
        setContentView(buildUi());
    }

    private int dp(float v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics());
    }

    private LinearLayout buildUi() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(dp(28), dp(28), dp(28), dp(28));
        root.setBackgroundColor(Color.rgb(18, 18, 24));

        TextView title = new TextView(this);
        title.setText("Mania Mods");
        title.setTextColor(Color.WHITE);
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView info = new TextView(this);
        info.setText(Prefs.hasData(this) ? "Add mods, turn them on or off, then play." : "Locate the Data.rsdk from your own copy of the game.\nIt is copied into the app once (about 200 MB); then choose Play.");
        info.setTextColor(Color.rgb(170, 170, 190));
        info.setTextSize(15);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, dp(14), 0, dp(20));
        root.addView(info);

        pick = new Button(this);
        pick.setText(Prefs.hasData(this) ? "Play" : "Locate Data.rsdk");
        pick.setOnClickListener(v -> { if (Prefs.hasData(this)) startGame(); else picker.launch(new String[] { "*/*" }); });
        root.addView(pick, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(56)));
        Button mods = new Button(this);
        mods.setText("Mods");
        mods.setOnClickListener(v -> startActivity(new Intent(this, ModsActivity.class)));
        root.addView(mods);

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(100);
        progress.setVisibility(android.view.View.GONE);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(24));
        lp.topMargin = dp(16);
        root.addView(progress, lp);

        status = new TextView(this);
        status.setTextColor(Color.rgb(170, 170, 190));
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, dp(10), 0, 0);
        root.addView(status);
        return root;
    }

    private void onPicked(Uri uri) {
        if (uri == null)
            return;
        pick.setEnabled(false);
        progress.setVisibility(android.view.View.VISIBLE);
        progress.setProgress(0);
        status.setText("Copying Data.rsdk…");
        DataImporter.importAsync(this, uri, new DataImporter.Listener() {
            @Override
            public void onProgress(int percent) {
                progress.setProgress(percent);
                status.setText("Copying Data.rsdk… " + percent + "%");
            }

            @Override
            public void onDone(String error) {
                progress.setVisibility(android.view.View.GONE);
                pick.setEnabled(true);
                if (error != null) {
                    status.setText(error);
                } else {
                    recreate();
                }
            }
        });
    }

    private void startGame() {
        startActivity(new Intent(this, ModsActivity.class).setAction("play"));
        finish();
    }

}
