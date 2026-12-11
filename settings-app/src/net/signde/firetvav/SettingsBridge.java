package net.signde.firetvav;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.UUID;

public final class SettingsBridge extends ContentProvider {
    static SharedPreferences store(Context context) {
        return context.getSharedPreferences("module", Context.MODE_PRIVATE);
    }

    static void wake(Context context) throws IOException {
        // Closing this file wakes Magisk. The module never opens files owned by the app.
        try (FileOutputStream out = new FileOutputStream(new File(context.getApplicationInfo().dataDir, "module-request"))) {
            out.write(1);
        }
    }

    static void request(Context context, String command) throws IOException {
        String id = UUID.randomUUID().toString();
        if (!store(context).edit().putString("request", id + ":" + command).commit())
            throw new IOException("Could not save the request");
        wake(context);
    }

    @Override public boolean onCreate() { return true; }

    @Override public Bundle call(String method, String arg, Bundle extras) {
        if (Binder.getCallingUid() != 0) throw new SecurityException("Module access only");
        SharedPreferences prefs = store(getContext());
        Bundle reply = new Bundle();
        String pending = prefs.getString("request", "");
        if ("request".equals(method)) {
            reply.putString("value", pending);
        } else if ("result".equals(method) && arg != null && !pending.isEmpty()
                && arg.startsWith(pending.substring(0, pending.indexOf(':') + 1))) {
            prefs.edit().remove("request").putString("state", arg.substring(arg.indexOf(':') + 1)).commit();
        }
        return reply;
    }

    @Override public Cursor query(Uri u, String[] p, String s, String[] a, String o) { throw new UnsupportedOperationException(); }
    @Override public String getType(Uri u) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri u, String s, String[] a) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri u, ContentValues v, String s, String[] a) { throw new UnsupportedOperationException(); }
}
