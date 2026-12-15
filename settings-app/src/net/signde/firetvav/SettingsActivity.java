package net.signde.firetvav;

import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.os.SystemClock;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.content.SharedPreferences;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.ScrollView;
import java.io.IOException;

public final class SettingsActivity extends Activity {
    private static final int LIME = 0xffc2f36a, LIGHT = 0xffeef3e9, MUTED = 0xffaab4ab;
    private static final int OVERLAY = 7, FILTERS = 8, RESET = 9;
    private final String[] keys = {"mvc", "ac4", "remote", "dnr", "nr", "sharp", "edge", "overlay"};
    private final String[] names = {"Blu-ray 3D (MVC)", "Hide AC-4 decoder", "Hide missing-remote prompt",
        "Deblocking", "Temporal noise filter", "Sharpening", "Edge smoothing",
        "Developer Tools audio overlay", "Picture filters", "Restore picture defaults"};
    private final String[] hints = {"Reduces block artifacts. Restart playback after turning it off.",
        "Reduces noise across frames. Restart playback after changing it.",
        "Boosts fine edges when the Cube upscales video.",
        "Smooths jagged edges and reduces ringing when upscaling."};
    private final LinearLayout[] rows = new LinearLayout[names.length];
    private final TextView[] labels = new TextView[names.length], details = new TextView[names.length],
        values = new TextView[names.length];
    private final boolean[] selected = new boolean[keys.length], available = new boolean[keys.length];
    private TextView title;
    private boolean picture;
    private final Handler handler = new Handler();
    private SharedPreferences prefs;
    private TextView feedback;
    private boolean ready;
    private long started;
    private String lastState = "";

    private int dp(int d) { return Math.round(d * getResources().getDisplayMetrics().density); }
    private TextView text(int size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setTextSize(size); t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        return t;
    }
    private void style(int i) {
        boolean focus = rows[i].isFocused();
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(9)); bg.setColor(focus ? 0xffd0eea3 : 0xff202925);
        rows[i].setBackground(bg);
        labels[i].setTextColor(focus ? 0xff132015 : LIGHT);
        details[i].setTextColor(focus ? 0xff34462c : MUTED);
        values[i].setTextColor(focus ? 0xff182d13 : LIME);
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = SettingsBridge.store(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff101713);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL); page.setPadding(dp(52),dp(24),dp(52),dp(18));
        scroll.addView(page); setContentView(scroll);
        title = text(32, LIGHT, true);
        page.addView(title);
        for (int i = 0; i < rows.length; i++) {
            final int index = i;
            LinearLayout row = rows[i] = new LinearLayout(this);
            row.setGravity(Gravity.CENTER_VERTICAL); row.setPadding(dp(18),dp(7),dp(18),dp(7));
            row.setFocusable(true); row.setFocusableInTouchMode(true); row.setClickable(true);
            LinearLayout.LayoutParams box = new LinearLayout.LayoutParams(-1, dp(i >= 3 && i != FILTERS ? 72 : 76));
            box.topMargin = dp(8); page.addView(row, box);
            LinearLayout words = new LinearLayout(this); words.setOrientation(LinearLayout.VERTICAL);
            row.addView(words, new LinearLayout.LayoutParams(0,-2,1));
            labels[i] = text(21,LIGHT,true); labels[i].setText(names[i]); words.addView(labels[i]);
            details[i] = text(15,MUTED,false); words.addView(details[i]);
            values[i] = text(19,LIME,true); row.addView(values[i]); style(i);
            row.setOnFocusChangeListener((v,f) -> style(index));
            row.setOnClickListener(v -> {
                if (index == FILTERS) { page(true, 3); return; }
                if (prefs.contains("request")) { retry(); return; }
                showLatestState();
                if (!ready) { send("status"); return; }
                if (index == RESET) { send("defaults"); return; }
                if (available[index] || selected[index])
                    send(keys[index] + (selected[index] ? "0" : "1"));
                else send("status");
            });
        }
        details[FILTERS].setText("Adjust noise reduction and upscaling for all players");
        values[FILTERS].setText("›");
        details[RESET].setText("Reset these four filters only");
        feedback = text(15, MUTED, false); feedback.setPadding(0,dp(8),0,0); page.addView(feedback);
        page(false, 0);
    }
    private void page(boolean filters, int focus) {
        picture = filters;
        title.setText(picture ? "Picture filters" : getTitle());
        for (int i = 0; i < rows.length; i++) {
            boolean onMain = i < 3 || i == OVERLAY || i == FILTERS;
            rows[i].setVisibility(onMain == picture ? View.GONE : View.VISIBLE);
        }
        rows[focus].requestFocus();
    }
    @Override public void onBackPressed() {
        if (picture) page(false, FILTERS);
        else super.onBackPressed();
    }
    private void send(String command) {
        started = SystemClock.elapsedRealtime();
        try { SettingsBridge.request(this, command); lastState = ""; ready = false; }
        catch (IOException e) { feedback.setText("Could not contact Fire TV AV."); }
    }
    private void retry() {
        try { SettingsBridge.wake(this); } catch (IOException ignored) { }
    }
    private void render(String[] s) {
        boolean running = s[2].equals("running");
        for (int i = 0; i < keys.length; i++) {
            available[i] = !s[2+i*2].equals("unavailable");
            selected[i] = s[1+i*2].equals("1");
            values[i].setText(selected[i] ? "On" : "Off");
        }
        details[0].setText(!available[0] ? "Helper unavailable on this Fire OS build" :
            running ? "Helper running" : selected[0] ? "Helper has not started" : "Helper stopped");
        details[1].setText(s[4].equals("unknown") ? "Decoder status unavailable" :
            !s[3].equals(s[4]) ? "Reboot to apply" : selected[1] ? "Decoder hidden" : "Decoder available");
        details[2].setText(!s[5].equals(s[6]) ? "Fire OS setting differs from your selection" :
            selected[2] ? "Automatic prompt suppressed at startup" : "Fire OS can show the prompt at startup");
        details[OVERLAY].setText(s[16].equals("failed") ? "Could not attach. Restart Developer Tools." :
            !available[OVERLAY] ? "Monitor unavailable. Requires Amazon System Status Monitor 5.01." :
            s[16].equals("active") ? "Connected to Amazon’s monitor. Use Advanced Options to see audio details." :
            s[16].equals("waiting") ? "Open the Developer Tools Menu and turn on Advanced Options." :
            "Show audio format, channels and estimated bitrate in Advanced Options.");
        int overrides = 0;
        for (int i = 3; i < OVERLAY; i++) {
            if (selected[i]) overrides++;
            boolean stockOn = i == 3 || i == 6;
            String actual = s[2+i*2];
            String label = selected[i] ? (stockOn ? "Off" : "On") : (stockOn ? "Default (on)" : "Default (off)");
            String hint = hints[i-3];
            if (!available[i]) {
                label = "Unavailable";
                hint = selected[i] ? "Press Select to clear the saved change" : "Unsupported on this Fire OS build";
            } else if (!actual.equals("saved") && !actual.equals(s[1+i*2])) {
                hint = "Driver setting differs from the saved choice";
            }
            values[i].setText(label);
            details[i].setText(hint);
        }
        values[FILTERS].setText((overrides == 0 ? "Default" : overrides + " changed") + "  ›");
        ready = true;
        feedback.setText(s[0].equals("ok") ? "" : "Could not apply the change. Check the status above.");
    }
    private void showLatestState() {
        String raw = prefs.getString("state","");
        if (raw.equals(lastState)) return;
        String[] state = raw.split(",");
        if (state.length == 1 + keys.length * 2) render(state);
        else feedback.setText("Settings and module versions differ. Restart the Cube after updating.");
        lastState = raw;
    }
    private final Runnable refresh = new Runnable() {
        public void run() {
            String pending = prefs.getString("request","");
            if (!pending.isEmpty()) {
                long elapsed = SystemClock.elapsedRealtime() - started;
                String message = elapsed < 6000 ? "Checking module…" :
                    "Waiting for Fire TV AV. Check that the module is enabled.";
                if (!message.contentEquals(feedback.getText())) feedback.setText(message);
                if (elapsed > 1500) retry();
            } else {
                showLatestState();
                if (ready && lastState.startsWith("ok,") && SystemClock.elapsedRealtime() - started > (lastState.endsWith(",starting") ? 4000 : 30000))
                    send("status");
            }
            handler.postDelayed(this,1000);
        }
    };
    @Override protected void onResume() {
        super.onResume();
        started = SystemClock.elapsedRealtime();
        if (prefs.contains("request")) retry(); else send("status");
        refresh.run();
    }
    @Override protected void onPause() { handler.removeCallbacks(refresh); super.onPause(); }
}
