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
 * sonicmania-mobile launcher: if Data.rsdk is already in the app's game folder, go straight
 * into the game. Otherwise ask the user to locate it once and copy it in.
 */
public class Launcher extends AppCompatActivity {
    private TextView status;
    private ProgressBar progress;
    private Button pick;
    private ActivityResultLauncher<String[]> picker;

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        if (Prefs.hasData(this)) {
            startGame();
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
        title.setText("Mania Mobile");
        title.setTextColor(Color.WHITE);
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView info = new TextView(this);
        info.setText("Locate the Data.rsdk from your own copy of the game.\nIt is copied into the app once (about 200 MB); after that the game starts directly.");
        info.setTextColor(Color.rgb(170, 170, 190));
        info.setTextSize(15);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, dp(14), 0, dp(20));
        root.addView(info);

        pick = new Button(this);
        pick.setText("Locate Data.rsdk");
        pick.setOnClickListener(v -> picker.launch(new String[] { "*/*" }));
        root.addView(pick, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(56)));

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
                    startGame();
                }
            }
        });
    }

    private void startGame() {
        // asked once: Plus content needs Sonic Mania Plus; the answer is saved and can be changed in Settings
        if (!Prefs.get(this).contains("plus")) {
            new androidx.appcompat.app.AlertDialog.Builder(this)
                .setTitle("Sonic Mania Plus content?")
                .setMessage("Encore Mode, Mighty and Ray are part of Sonic Mania Plus. Turn them on only if you own Plus.\n\n"
                            + "You can change this later in Settings.")
                .setCancelable(false)
                .setPositiveButton("I own Plus: turn on", (d, w) -> choosePlus(true))
                .setNegativeButton("Without Plus", (d, w) -> choosePlus(false))
                .show();
            return;
        }
        startActivity(new Intent(this, RSDK.class));
        finish();
    }

    private void choosePlus(boolean on) {
        Prefs.get(this).edit().putBoolean("plus", on).apply();
        startGame();
    }
}
