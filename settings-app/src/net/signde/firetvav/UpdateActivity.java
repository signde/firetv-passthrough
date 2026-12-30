package net.signde.firetvav;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public final class UpdateActivity extends Activity {
    private SharedPreferences prefs;
    private LinearLayout page;
    private TextView status, check, auto, notes, install, summary;
    private int dp(int d) { return Math.round(d * getResources().getDisplayMetrics().density); }

    private TextView text(String label, int size, int color) {
        TextView t = new TextView(this);
        t.setText(label);
        t.setTextSize(size);
        t.setTextColor(color);
        page.addView(t);
        return t;
    }

    private void style(TextView t, boolean focused) {
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(9));
        bg.setColor(focused ? 0xffd0eea3 : 0xff202925);
        t.setTextColor(!t.isEnabled() ? 0xff98a29a : focused ? 0xff132015 : 0xffeef3e9);
        t.setBackground(bg);
    }

    private TextView button(String label, Runnable action) {
        TextView t = text(label, 20, 0xffeef3e9);
        t.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        t.setPadding(dp(18), dp(12), dp(18), dp(12));
        LinearLayout.LayoutParams box = new LinearLayout.LayoutParams(-1, -2);
        box.topMargin = dp(9);
        t.setLayoutParams(box);
        t.setFocusable(true);
        t.setOnClickListener(v -> action.run());
        t.setOnFocusChangeListener((v, focused) -> style(t, focused));
        style(t, false);
        return t;
    }

    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        Updates.init(this);
        prefs = SettingsBridge.store(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff101713);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(52), dp(24), dp(52), dp(22));
        scroll.addView(page);
        setContentView(scroll);
        text("Updates", 32, 0xffeef3e9).setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        summary = text("", 17, 0xffaab4ab);
        status = text("", 19, 0xffc2f36a);
        status.setPadding(0, dp(14), 0, dp(6));
        check = button("Check for updates", Updates::check);
        auto = button("", () -> {
            prefs.edit().putBoolean("autoCheck", !prefs.getBoolean("autoCheck", false)).apply();
            render();
        });
        notes = button("What’s new", () -> {
            Release r = Updates.offer;
            if (r != null) {
                AlertDialog dialog = new AlertDialog.Builder(this).setTitle("Fire TV AV " + r.version)
                    .setMessage(r.notes).setPositiveButton("Close", null).show();
                dialog.getWindow().setDimAmount(0.95f);
            }
        });
        install = button("Install and restart…", this::confirm);
        text("Checks include experimental GitHub prereleases. Installation always requires confirmation.",
            15, 0xffaab4ab).setPadding(0, dp(12), 0, 0);
    }

    private void confirm() {
        Release r = Updates.offer;
        if (r == null || Updates.busy) return;
        String mode = updateMode();
        if (mode == null) return;
        boolean pair = mode.equals("pair");
        AlertDialog dialog = new AlertDialog.Builder(this)
            .setTitle("Install Fire TV AV " + r.version + "?")
            .setMessage((pair ? "The main module and native PCM companion will update together."
                : "Only the main module will update.") +
                "\n\nThe Cube will restart after verification. This interrupts playback. Keep the Cube powered on.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Install and restart", (d, which) -> Updates.install(r, pair)).show();
        dialog.getWindow().setDimAmount(0.95f);
        dialog.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocus();
    }

    private String updateMode() {
        if (prefs.contains("request")) return null;
        String mode = prefs.getString("updateMode", "");
        return mode.equals("single") || mode.equals("pair") ? mode : null;
    }

    private void render() {
        String mode = updateMode();
        String modules = mode == null ? "Waiting for module status. Reopen Fire TV AV if this persists." :
            mode.equals("pair") ? "Main module and native PCM companion" : "Main module";
        summary.setText("Installed   " + Updates.installed + "     •     " + modules);
        status.setText(Updates.message.isEmpty() ? "Check GitHub for a newer version." : Updates.message);
        auto.setText("Check when Fire TV AV opens     " + (prefs.getBoolean("autoCheck", false) ? "On" : "Off"));
        boolean available = Updates.offer != null;
        notes.setVisibility(available ? View.VISIBLE : View.GONE);
        install.setVisibility(available ? View.VISIBLE : View.GONE);
        for (TextView t : new TextView[]{check, auto, notes, install}) {
            t.setEnabled(!Updates.busy && (t != install || mode != null));
            style(t, t.isFocused());
        }
        if (!Updates.busy && getCurrentFocus() == null) check.requestFocus();
    }

    private final SharedPreferences.OnSharedPreferenceChangeListener changed = (p, key) -> render();
    @Override protected void onResume() {
        super.onResume();
        Updates.listener = this::render;
        prefs.registerOnSharedPreferenceChangeListener(changed);
        render();
    }
    @Override protected void onPause() {
        prefs.unregisterOnSharedPreferenceChangeListener(changed);
        Updates.listener = null;
        super.onPause();
    }
    @Override public void onBackPressed() {
        if (!Updates.installing) super.onBackPressed();
    }
}
