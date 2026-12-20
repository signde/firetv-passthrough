package net.signde.firetvav;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.os.Handler;
import android.os.Looper;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.net.*;
import java.nio.file.Files;
import java.util.concurrent.Executors;
import java.util.concurrent.ExecutorService;
import javax.net.ssl.HttpsURLConnection;

final class Updates {
    private static final String API = "https://api.github.com/repos/signde/firetv-passthrough/releases?per_page=30";
    private static final String DOWNLOAD = "https://github.com/signde/firetv-passthrough/releases/download/";
    private static final String MANIFEST = "firetv-av-update.txt";
    private static final Handler ui = new Handler(Looper.getMainLooper());
    private static final ExecutorService worker = Executors.newSingleThreadExecutor();
    static Runnable listener;
    static volatile String token;
    static boolean busy, installing;
    static String message = "", installed;
    static int current;
    static Release offer;
    private static byte[] signed;
    private static Context app;

    static void init(Context context) {
        if (app != null) return;
        app = context.getApplicationContext();
        try {
            PackageInfo info = app.getPackageManager().getPackageInfo(app.getPackageName(), 0);
            installed = info.versionName;
            current = info.versionCode;
        } catch (Exception e) { throw new IllegalStateException(e); }
        clearFiles();
    }

    private static void clearFiles() {
        for (String name : new String[]{"manifest", "main.zip", "pcm.zip"})
            new File(app.getCacheDir(), name).delete();
    }

    private static void display(String text, boolean running) {
        busy = running;
        if (!running) installing = false;
        message = text;
        if (listener != null) listener.run();
    }

    private static void fetch(String address, OutputStream out, int limit) throws IOException {
        URL url = new URL(address);
        for (int hop = 0; hop < 5; hop++) {
            String host = url.getHost();
            if (!"https".equals(url.getProtocol()) || url.getUserInfo() != null ||
                (url.getPort() != -1 && url.getPort() != 443) ||
                !(host.equals("api.github.com") || host.equals("github.com") ||
                  host.equals("release-assets.githubusercontent.com") || host.equals("objects.githubusercontent.com")))
                throw new IOException("Unexpected download address");
            HttpURLConnection conn = (HttpsURLConnection) url.openConnection();
            try {
                conn.setInstanceFollowRedirects(false);
                conn.setConnectTimeout(12000);
                conn.setReadTimeout(25000);
                conn.setUseCaches(false);
                conn.setRequestProperty("User-Agent", "FireTVAV/" + installed);
                int status = conn.getResponseCode();
                if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                    url = new URL(url, conn.getHeaderField("Location"));
                    continue;
                }
                if (status != 200) throw new IOException("HTTP " + status);
                byte[] block = new byte[32768];
                try (InputStream in = conn.getInputStream()) {
                    for (int n; (n = in.read(block)) != -1;) {
                        limit -= n;
                        if (limit < 0) throw new IOException("Download too large");
                        out.write(block, 0, n);
                    }
                }
                return;
            } finally { conn.disconnect(); }
        }
        throw new IOException("Too many redirects");
    }

    private static byte[] read(String address, int limit) throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        fetch(address, output, limit);
        return output.toByteArray();
    }

    // GitHub's /latest excludes our experimental releases. Ignore unrelated tags and assets.
    static String newest(JSONArray list, String local) throws Exception {
        String best = local;
        for (int i = 0; i < list.length(); i++) {
            JSONObject item = list.getJSONObject(i);
            String tag = item.getString("tag_name");
            if (item.optBoolean("draft") || !tag.startsWith("v")) continue;
            String version = tag.substring(1);
            if (!Release.validVersion(version) || Release.compare(version, best) <= 0) continue;
            JSONArray files = item.getJSONArray("assets");
            for (int j = 0; j < files.length(); j++)
                if (MANIFEST.equals(files.getJSONObject(j).getString("name"))) best = version;
        }
        return best;
    }

    static void check() {
        if (busy) return;
        offer = null;
        signed = null;
        display("Checking GitHub…", true);
        worker.execute(() -> {
            try {
                String v = newest(new JSONArray(new String(read(API, 4 * 1024 * 1024), "UTF-8")), installed);
                if (installed.equals(v)) {
                    ui.post(() -> display("No newer signed release found.", false));
                    return;
                }
                byte[] data = read(DOWNLOAD + "v" + v + "/" + MANIFEST, Release.MAX_MANIFEST);
                Release release = new Release(data);
                Release.require(release.version.equals(v) && release.code > current);
                ui.post(() -> {
                    offer = release;
                    signed = data;
                    display("Version " + release.version + " available", false);
                });
            } catch (Exception e) {
                ui.post(() -> display("Could not check GitHub or verify this release. Try again later.", false));
            }
        });
    }

    static void install(Release release, boolean pair) {
        if (busy || release != offer) return;
        installing = true;
        display("Downloading and checking the signed update…", true);
        worker.execute(() -> {
            try {
                File dir = app.getCacheDir();
                if (dir.getUsableSpace() < 256L * 1024 * 1024 + release.sizes[0] + release.sizes[1]) {
                    progress("space");
                    return;
                }
                clearFiles();
                File manifest = new File(dir, "manifest");
                Files.write(manifest.toPath(), signed);
                String base = DOWNLOAD + "v" + release.version + "/firetv-av-";
                for (int i = 0; i < (pair ? 2 : 1); i++) {
                    File zip = new File(dir, i == 0 ? "main.zip" : "pcm.zip");
                    try (OutputStream out = new FileOutputStream(zip)) {
                        fetch(base + (i == 0 ? "" : "native-pcm-") + "v" + release.version + ".zip",
                            out, release.sizes[i]);
                    }
                    release.check(zip, i);
                }
                SettingsBridge.install(app, Release.hash(manifest), pair);
                String id = token;
                ui.postDelayed(() -> {
                    if (id.equals(token) && installing && !claimed) progress("timeout");
                }, 17000);
            } catch (Exception e) { progress("download"); }
        });
    }

    private static boolean claimed;
    static void progress(String state) {
        ui.post(() -> {
            String error;
            switch (state) {
                case "verifying":
                    claimed = true;
                    String active = token;
                    ui.postDelayed(() -> {
                        if (active != null && active.equals(token) && installing)
                            display("Still waiting for Magisk. Check module status before restarting.", true);
                    }, 120000);
                    display("Checking firmware and verifying the update…", true);
                    return;
                case "staging": display("Installing with Magisk. Keep the Cube powered on.", true); return;
                case "rebooting": clearFiles(); display("Verified. Restarting the Cube…", true); return;
                case "manual": error = "Update staged. Restart the Cube manually."; break;
                case "repair": error = "Check pending modules in Magisk before restarting."; break;
                case "timeout": error = "Module did not respond. Check that Fire TV AV is enabled."; break;
                case "package": error = "Could not verify the Fire TV AV app installed by Magisk."; break;
                case "companion": error = "Companion status changed. Reopen Fire TV AV and check Magisk."; break;
                case "busy": error = "Module state changed or an update is pending. Check Magisk."; break;
                case "space": error = "Free at least 350 MB of internal storage and try again."; break;
                case "firmware": error = "This update could not verify your firmware."; break;
                case "install": error = "Installation failed. Pending changes were undone."; break;
                default: error = "Download or verification failed. Nothing was installed.";
            }
            claimed = false;
            token = null;
            clearFiles();
            display(error, false);
        });
    }
}
