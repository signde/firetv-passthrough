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
    private static final int PCM = 7, MONO = 8, HANDOFF = 9, OVERLAY = 10, CHROMA = 11, BYPASS = 12,
        HDR10 = 13, DVBLACK = 14, LEVELS = 15, LEVEL5 = 16, LEVEL5_MENU = 17, LEVEL5_SUBTITLE = 18, LEVEL5_CROPPED = 19,
        LEVEL6 = 20, VC1 = 21, USB = 22, USB_VOLUME = 23, HDMI_INPUT = 24, BYPASS_HD = 25,
        AV1 = 26, HCHROMA = 27, BYPASS_FILTER = 28, DVD_COLOR = 29, FILTERS = 30, RESET = 31, UPDATES = 32;
    private final String[] keys = {"mvc", "ac4", "remote", "dnr", "nr", "sharp", "edge", "pcm", "mono", "handoff",
        "overlay", "chroma", "skipdi", "hdrbits", "dvblack", "dvl", "dvbars", "dvmenu", "dvsubs", "dvcrop", "dvsix", "wvc",
        "usb", "usbvol", "hdmiin", "skiphd", "avbits", "hchroma", "skipcnf", "dvdcolor"};
    // The rows from top to bottom.
    private static final int[] ORDER = {0, 1, 2, 3, 4, 5, 6, PCM, MONO, HANDOFF, USB, USB_VOLUME, HDMI_INPUT, OVERLAY,
        CHROMA, HCHROMA, DVD_COLOR, BYPASS, BYPASS_HD, BYPASS_FILTER, HDR10, AV1, DVBLACK, LEVELS, LEVEL5, LEVEL5_MENU, LEVEL5_SUBTITLE, LEVEL5_CROPPED, LEVEL6, VC1, FILTERS, RESET, UPDATES};
    private final String[] names = {"Blu-ray 3D (MVC)", "Hide AC-4 decoder", "Hide missing-remote prompt",
        "Deblocking", "Temporal noise filter", "Sharpening", "Edge smoothing",
        "Native-rate PCM", "Mono movie tracks", "Release when needed",
        "Developer Tools audio overlay", "Vertical chroma position", "Bypass deinterlacing for 4K",
        "Full HDR10 bit depth", "Correct Dolby Vision brightness",
        "Restore DV levels", "Level 5 (black bars)", "Clear level 5 for menus",
        "Clear level 5 for subtitles", "Auto level 5 for cropped video", "Level 6 (HDR10 values)",
        "Enable VC-1 decoder", "Direct USB DAC output", "USB DAC volume control",
        "HDMI input at 48 kHz",
        "Allow deinterlacer bypass for 1080p",
        "Full AV1 bit depth",
        "Horizontal chroma position",
        "Allow color noise filter bypass for 4K",
        "Correct DVD colors",
        "Picture filters", "Restore picture defaults", "Updates"};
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
    private boolean announced;
    private final Handler handler = new Handler();
    private SharedPreferences prefs;
    private TextView feedback;
    private boolean ready;
    private long started;
    private String lastState = "";

    private int dp(int d) { return Math.round(d * getResources().getDisplayMetrics().density); }
    // Rows on the Picture filters page: filters, player options and reset.
    private static boolean filterRow(int i) { return i >= 3 && i < PCM || i == CHROMA || i == HCHROMA || i == DVD_COLOR || i == BYPASS || i == BYPASS_HD || i == BYPASS_FILTER || i == RESET; }
    // The setting an option belongs to, or -1. It is drawn under that and shown only while that has a use for it.
    private static int parent(int i) {
        return i == MONO || i == HANDOFF || i == USB ? PCM : i == USB_VOLUME ? USB : i == LEVEL5_MENU || i == LEVEL5_SUBTITLE ? LEVEL5 :
            i == LEVEL5 || i == LEVEL5_CROPPED || i == LEVEL6 ? LEVELS : -1;
    }
    private static int depth(int i) { return parent(i) < 0 ? 0 : 1 + depth(parent(i)); }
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
        Updates.init(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff101713);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL); page.setPadding(dp(52),dp(24),dp(52),dp(18));
        scroll.addView(page); setContentView(scroll);
        title = text(32, LIGHT, true);
        page.addView(title);
        for (int i : ORDER) {
            final int index = i;
            LinearLayout row = rows[i] = new LinearLayout(this);
            row.setGravity(Gravity.CENTER_VERTICAL); row.setPadding(dp(18),dp(7),dp(18),dp(7));
            row.setFocusable(true); row.setFocusableInTouchMode(true); row.setClickable(true);
            LinearLayout.LayoutParams box = new LinearLayout.LayoutParams(-1, dp(i == HANDOFF ? 110 : i == USB || i == USB_VOLUME ? 90 : filterRow(i) || depth(i) > 0 ? 72 : 76));
            box.topMargin = dp(depth(i) > 0 ? 4 : 8);
            box.leftMargin = dp(40 * depth(i));
            page.addView(row, box);
            LinearLayout words = new LinearLayout(this); words.setOrientation(LinearLayout.VERTICAL);
            row.addView(words, new LinearLayout.LayoutParams(0,-2,1));
            labels[i] = text(21,LIGHT,true); labels[i].setText(names[i]); words.addView(labels[i]);
            details[i] = text(15,MUTED,false); words.addView(details[i]);
            values[i] = text(19,LIME,true); row.addView(values[i]); style(i);
            row.setOnFocusChangeListener((v,f) -> style(index));
            row.setOnClickListener(v -> {
                if (index == UPDATES) {
                    startActivity(new android.content.Intent(this, UpdateActivity.class));
                    return;
                }
                if (Updates.installing) return;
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
        details[FILTERS].setText("Adjust noise reduction, upscaling and chroma position");
        values[FILTERS].setText("›");
        details[RESET].setText("Reset all ten picture options. Reboot to apply player options.");
        feedback = text(15, MUTED, false); feedback.setPadding(0,dp(8),0,0); page.addView(feedback);
        page(false, 0);
        if (b == null && prefs.getBoolean("autoCheck", false)) Updates.check();
    }
    private void updateRow() {
        String receipt = prefs.getString("installed", "");
        String label = receipt.startsWith(Updates.current + ":") ? "Updated to " : "Installed ";
        details[UPDATES].setText(label + Updates.installed + (receipt.endsWith(":pair") ?
            " including native PCM" : "") + (Updates.message.isEmpty() ? "" : "   •   " + Updates.message));
        values[UPDATES].setText(Updates.offer == null ? "›" : "New  ›");
        boolean success = receipt.startsWith(Updates.current + ":");
        if (ready && !announced && (success || Updates.offer != null)) {
            announced = true;
            String notice = success ? "Fire TV AV " + Updates.installed + " installed" +
                (receipt.endsWith(":pair") ? " with the native PCM companion" : "") :
                "Fire TV AV " + Updates.offer.version + " available. Open Updates to review.";
            android.widget.Toast.makeText(this, notice, android.widget.Toast.LENGTH_LONG).show();
            if (success) prefs.edit().remove("installed").apply();
        }
    }
    private void page(boolean filters, int focus) {
        picture = filters;
        title.setText(picture ? "Picture filters" : getTitle());
        showRows();
        rows[focus].requestFocus();
    }
    // Menus and subtitles clear both kinds of level 5: the film’s and the one for cropped video.
    private boolean usesOptions(int i) {
        return available[i] && (selected[i] || i == LEVEL5 && selected[LEVEL5_CROPPED]);
    }
    private boolean shown(int i) {
        int p = parent(i);
        return filterRow(i) == picture && (p < 0 || usesOptions(p) && shown(p));
    }
    private void showRows() {
        for (int i = 0; i < rows.length; i++) {
            if (parent(i) >= 0 && !shown(i) && rows[i].isFocused()) {
                int p = parent(i);
                while (!shown(p)) p = parent(p);
                rows[p].requestFocus();
            }
            rows[i].setVisibility(shown(i) ? View.VISIBLE : View.GONE);
        }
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
        // Native-rate PCM is in this module; 16-bit and mono apps also need the Zygisk companion, which keeps the
        // settings for mono and for a paused app's hi-res output. The boot marker indicates configuration, not
        // per-player conversion.
        String pcm = s[2+PCM*2], companion = s[2+MONO*2], floatOnly = "For float PCM. ";
        available[MONO] = companion.equals("nozygisk") || companion.equals("off") || companion.equals("enabled");
        details[PCM].setText(!available[PCM] ? "Cube 3 only" :
            pcm.equals("starting") ? "Turns on once the audio runtime is ready, about a minute after boot" :
            pcm.equals("noguard") ? "The hi-res renderer fix is unavailable on this firmware." :
            !pcm.equals(s[1+PCM*2]) ? "Reboot to apply" :
            !selected[PCM] ? "Stereo and mono play through Android's mixer at 48 kHz" :
            companion.equals("enabled") ? "Companion enabled for 16-bit stereo and mono in supported apps." :
            companion.equals("none") ? floatOnly + "16-bit and mono need the companion module" :
            companion.equals("pending") ? floatOnly + "Reboot to finish installing the companion" :
            companion.equals("nozygisk") ? floatOnly + "Enable Zygisk and reboot to use the companion." :
            floatOnly + "Reboot to enable the companion");
        values[MONO].setText(selected[MONO] ? "Center" : "Left and right");
        details[MONO].setText(!available[MONO] ? "Needs the Zygisk companion module" :
            !pcm.equals("1") || !companion.equals("enabled") ? "Takes effect when native-rate PCM and the companion are enabled" :
            (selected[MONO] ? "Center channel" : "Left and right") + " over HDMI. Restart the player app after changing.");
        String handoff = s[2+HANDOFF*2];
        available[HANDOFF] = available[MONO] && !handoff.equals("outdated");
        details[HANDOFF].setText(handoff.equals("outdated") ? "Update the companion module to use this" :
            !available[HANDOFF] ? "Needs the Zygisk companion module" :
            !pcm.equals("1") || !companion.equals("enabled") ? "Takes effect when native-rate PCM and the companion are enabled" :
            "Apps like Wholphin Music, Spotify, VLC or VRT MAX hold native-rate output even after you leave them.\n" +
            "Forces a release only if another app wants it. If forced, they resume within ¼ second of the pause.\n" +
            "Reboot after changing.");
        String usb = s[2+USB*2];
        details[USB].setText(!available[USB] ? "Unavailable on this Fire OS build" :
            usb.equals("noguard") ? "The USB audio fix could not start. Check the module log." :
            usb.equals("starting") ? "Turns on once the audio runtime is ready, about a minute after boot" :
            usb.equals("nocompanion") && selected[USB] ? "Most apps still play through Android’s mixer. " + (
                companion.equals("none") ? "Install the Zygisk companion module." :
                companion.equals("nozygisk") ? "Enable Zygisk and reboot." :
                companion.equals("enabled") ? "Update the companion module." : "Reboot to enable the companion.") :
            !usb.equals(s[1+USB*2]) ? "Reboot to apply" :
            (selected[USB] ? "Stereo music plays at its own rate, with other sounds silent." :
            "A USB DAC gets everything resampled by Android’s mixer." +
                (companion.equals("enabled") ? "" : " Needs the Zygisk companion module.")) +
            "\nCommunity-supported: tested and maintained by users with a USB DAC.");
        details[USB_VOLUME].setText(!s[2+USB_VOLUME*2].equals(s[1+USB_VOLUME*2]) ?
            (selected[USB_VOLUME] ? "Reboot to apply. Starts low." :
                "Reboot to apply. Always at full level then:\nturn the amplifier down first, and don’t use headphones.") :
            selected[USB_VOLUME] ? "The remote’s volume buttons change the DAC’s level only.\nStarts low when switched on." :
            "Line output, always at full level. Not for headphones.");
        String input = s[2+HDMI_INPUT*2];
        details[HDMI_INPUT].setText(!available[HDMI_INPUT] ? "Unavailable on this Fire OS build" :
            input.equals("failed") && selected[HDMI_INPUT] ? "Could not start. Check the module log." :
            !input.equals(s[1+HDMI_INPUT*2]) && !input.equals("failed") ? "Reboot to apply" :
            selected[HDMI_INPUT] ? "A USB DAC gets the full sound of the HDMI input" :
            "Fire OS uses 8 kHz with many USB DACs, and most of the sound is lost");
        String overlay = s[2+OVERLAY*2];
        details[OVERLAY].setText(overlay.equals("starting") ? "Connecting to Amazon’s monitor…" :
            overlay.equals("failed") ? "Could not attach. Restart Developer Tools." :
            !available[OVERLAY] ? "Monitor unavailable. Requires Amazon System Status Monitor 5.01." :
            overlay.equals("active") ? "Connected to Amazon’s monitor. Use Advanced Options to see audio details." :
            overlay.equals("waiting") ? "Open the Developer Tools Menu and turn on Advanced Options." :
            "Show audio format, channels and estimated bitrate in Advanced Options.");
        int overrides = 0;
        for (int i = 3; i < PCM; i++) {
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
        for (int i : new int[] {CHROMA, BYPASS, BYPASS_HD, BYPASS_FILTER}) {
            if (selected[i]) overrides++;
            String actual = s[2+i*2];
            details[i].setText(!available[i] ? "Requires a supported Cube 3 and the FEL helper" :
                actual.equals("failed") && selected[i] ? "Chroma helper failed to start. Check the module log." :
                !actual.equals(s[1+i*2]) && !actual.equals("failed") ? "Reboot to apply" :
                i == CHROMA ? "Follow the video’s chroma placement in compatible players." :
                i == BYPASS ? "Skip deinterlacing and noise filters for progressive 4K SDR and HDR10." :
                i == BYPASS_HD ? "Let players skip deinterlacing and noise filters where it corrects 1080p color." :
                "Let players keep the fine color detail that Fire OS smooths in 4K.");
        }
        if (selected[HCHROMA]) overrides++;
        details[HCHROMA].setText(!available[HCHROMA] ? "Unavailable on this Fire OS build" :
            s[2+HCHROMA*2].equals("failed") && selected[HCHROMA] ? "Helper failed to start. Check the module log." :
            "Fire OS puts the color of some video half a pixel too far right.");
        if (selected[DVD_COLOR]) overrides++;
        details[DVD_COLOR].setText(!available[DVD_COLOR] ? "Unavailable on this Fire OS build" :
            s[2+DVD_COLOR*2].equals("failed") && selected[DVD_COLOR] ? "Helper failed to start. Check the module log." :
            "By converting SD colors to HD. Fire OS doesn’t, so reds and greens are off.");
        details[HDR10].setText(!available[HDR10] ? "Unavailable on this Fire OS build" :
            s[2+HDR10*2].equals("failed") && selected[HDR10] ? "Helper failed to start. Check the module log." :
            "Sends HDR10 and HLG with 12 bits. Fire OS uses 8 for Dolby Vision displays.");
        details[DVBLACK].setText(!available[DVBLACK] ? "Unavailable on this Fire OS build" :
            s[2+DVBLACK*2].equals("failed") && selected[DVBLACK] ? "Helper failed to start. Check the module log." :
            "The Cube sends Dolby Vision slightly too dark, mostly near black");
        String levels = s[2+LEVELS*2];
        details[LEVELS].setText(!available[LEVELS] ? "Unavailable on this Fire OS build" :
            levels.equals("failed") && selected[LEVELS] ? "Helper failed to start. Check the module log." :
            "Stops Fire OS from stripping DV levels before sending to the display");
        details[LEVEL5].setText(selected[LEVEL5] ? "Tells the display where the picture ends and the film’s black bars begin" :
            "Sends zeros instead of the film’s black bars");
        details[LEVEL5_MENU].setText(selected[LEVEL5_MENU] ?
            "Lets the display show menus in the black bars. Always cleared in apps that don’t report them." :
            "Menus may not show in the black bars");
        details[LEVEL5_SUBTITLE].setText(selected[LEVEL5_SUBTITLE] ?
            "Lets the display show subtitles in the black bars. Always cleared in apps that don’t report them." :
            "Subtitles may not show in the black bars");
        details[LEVEL5_CROPPED].setText(selected[LEVEL5_CROPPED] ?
            "Keeps the added black bars dark. Turn off if your display crops or shifts the picture." :
            "Leaves out the black bars added around cropped video");
        details[LEVEL6].setText(selected[LEVEL6] ? "Sends the film’s HDR10 brightness values too" :
            "Leaves out the film’s HDR10 brightness values");
        String vc1 = s[2+VC1*2];
        details[VC1].setText(!available[VC1] ? "Unavailable on this Fire OS build" :
            vc1.equals("failed") && selected[VC1] ? "Could not start. Turn it off and on, then reboot, to try again." :
            !vc1.equals(s[1+VC1*2]) && !vc1.equals("failed") ? "Reboot to apply" :
            selected[VC1] ? "Players can use the Cube’s own decoder for VC-1 Blu-ray video" :
            "Fire OS hides the Cube’s decoder for VC-1 Blu-ray video from apps");
        details[AV1].setText(!available[AV1] ? "Unavailable on this Fire OS build" :
            s[2+AV1*2].equals("failed") && selected[AV1] ? "Helper failed to start. Check the module log." :
            "Shows 1080p AV1 with all 10 bits. Fire OS rounds it to 8.");
        values[FILTERS].setText((overrides == 0 ? "Default" : overrides + " changed") + "  ›");
        showRows();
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
                updateRow();
                long interval = lastState.endsWith(",starting") ? 4000 : 30000;
                if (ready && lastState.startsWith("ok,") && SystemClock.elapsedRealtime() - started > interval)
                    send("status");
            }
            handler.postDelayed(this,1000);
        }
    };
    @Override protected void onResume() {
        super.onResume();
        Updates.listener = this::updateRow;
        updateRow();
        started = SystemClock.elapsedRealtime();
        if (prefs.contains("request")) retry(); else send("status");
        refresh.run();
    }
    @Override protected void onPause() { Updates.listener = null; handler.removeCallbacks(refresh); super.onPause(); }
}
