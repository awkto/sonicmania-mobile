// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import android.os.Bundle;
import android.view.View;
import android.widget.*;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import java.io.IOException;
import java.util.Collections;

public class ModsActivity extends AppCompatActivity {
    private ModStore store;
    private LinearLayout list;
    private ActivityResultLauncher<String[]> picker;
    private boolean busy;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        store = new ModStore(this);
        picker = registerForActivityResult(new ActivityResultContracts.OpenDocument(), uri -> {
            if (uri != null) run(() -> store.install(uri));
        });
        ScrollView scroll = new ScrollView(this);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        int pad = (int)(20 * getResources().getDisplayMetrics().density);
        list.setPadding(pad, pad, pad, pad);
        scroll.addView(list);
        setContentView(scroll);
        refresh("");
    }

    @Override public void onBackPressed() {
        if (!busy) super.onBackPressed();
    }

    private void label(String text, int size) {
        TextView view = new TextView(this);
        view.setTextSize(size);
        view.setText(text);
        list.addView(view);
    }

    private Button button(String title, View.OnClickListener action) {
        Button b = new Button(this);
        b.setText(title);
        b.setOnClickListener(action);
        return b;
    }

    private interface Change { void apply() throws IOException; }

    private void run(Change change) {
        busy = true;
        list.removeAllViews();
        label("Updating mods…", 20);
        new Thread(() -> {
            try {
                change.apply();
                runOnUiThread(() -> refresh(""));
            } catch (Exception e) {
                runOnUiThread(() -> refresh("Change failed. " + e.getMessage()));
            }
        }).start();
    }

    private void move(int index, int delta) {
        run(() -> {
            Collections.swap(store.mods, index, index + delta);
            store.save();
        });
    }

    private void refresh(String message) {
        busy = false;
        list.removeAllViews();
        label("Mods", 28);
        label("Only install trusted mods. Native libraries run with full access to this app and its saves. "
                + "New mods start off. Changes apply when you press Play.", 16);
        list.addView(button("Add ZIP", v -> picker.launch(new String[]{"*/*"})));
        list.addView(button("Done", v -> finish()));
        if (!message.isEmpty()) label(message, 18);
        try {
            store.load();
        } catch (IOException e) {
            label("Cannot read mods. " + e.getMessage(), 16);
            return;
        }
        if (store.mods.isEmpty()) label("No mods installed", 18);
        for (int i = 0; i < store.mods.size(); i++) {
            int index = i;
            ModStore.Mod mod = store.mods.get(i);
            CheckBox check = new CheckBox(this);
            check.setText((i + 1) + ". " + mod.description);
            check.setChecked(mod.enabled);
            check.setOnCheckedChangeListener((v, on) -> run(() -> {
                mod.enabled = on;
                store.save();
            }));
            list.addView(check);
            LinearLayout actions = new LinearLayout(this);
            if (i > 0) actions.addView(button("Up", v -> move(index, -1)));
            if (i + 1 < store.mods.size()) actions.addView(button("Down", v -> move(index, 1)));
            actions.addView(button("Delete", v -> new AlertDialog.Builder(this)
                    .setTitle("Delete mod and any saves in its folder?")
                    .setMessage(mod.description)
                    .setNegativeButton("Cancel", null)
                    .setPositiveButton("Delete", (d, w) -> run(() -> store.remove(mod))).show()));
            list.addView(actions);
        }
    }
}
