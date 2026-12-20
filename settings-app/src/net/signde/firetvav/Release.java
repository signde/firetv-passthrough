package net.signde.firetvav;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.*;
import java.security.spec.X509EncodedKeySpec;
import java.util.*;
import java.util.zip.*;

// Used by the UI, the trusted module process and the offline signing tool.
public final class Release {
    public static final String FORMAT = "Fire TV AV update v1";
    public static final int MAX_MANIFEST = 32768;
    private static final String KEY = "MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAv++zEF9cM9CbtQngkGkP4JEyYcUiL50+DlDbiyxdlohr34lt9ii0XHqQMcJrS9AcPnbmc2BDX/qwJsPRrchIxlVx7Yfb4Rc3qYHMRIrrIcwGqyddrT3vZoNaUNdCVNsnhYAJG8Emr7VVgUJtybqBOKavp3Jnuepe7D/RHcVZhP5C0eiR5PN5gObsPXNFEkwAPfOkAUI7Zpgi/gjloDuZMO8L0S1gcf30KKyco8cZmgDaKnjvDoV1jO9bGNvwdUYOCb3lOseVjvsdCh+7SFmT81o8hXpHUJUWiyce7QXW2eGZN8yEzgVueXur/N+EFtQJVMlja9nAGr/3RJVXHJHdMgNyVfBURd3VJ5DxpJydjMK2gl0HzbjMSgMOgubnkLXAhpREHeA2mT75BvER/pzPp4ia5q5HoHN+jdHRQt5LwAQmWOVEALem871/RUQz6/DgiwMzEkWOfikbruzAq6/+7D4ZnFNvrRGygugdh1NV7mF1mTetjwLT2//KA/q4oLYmBQe9O35WpCYRaw5E/MGai5k03gmTs7OG77bx5leS4/638fywyox++bXqE5QTFGvWnwU0oDLg3ZdRklOv3zkl2yhNykHFmlgdkFl4GimEDHhP3+1X7YhxnWbvL1qquV1EEI2BXSYEurzw5InW0YCuPgKWer/AahYveodGzBYFCRcCAwEAAQ==";
    public final String version, notes;
    public final int code;
    private final String[] hashes = new String[2];
    public final int[] sizes = new int[2];

    public static void require(boolean ok) throws IOException {
        if (!ok) throw new IOException("Release verification failed");
    }

    public static String hash(File file) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buffer = new byte[65536];
        try (InputStream in = new FileInputStream(file)) {
            for (int n; (n = in.read(buffer)) != -1;) md.update(buffer, 0, n);
        }
        StringBuilder hex = new StringBuilder();
        for (byte b : md.digest()) hex.append(String.format(Locale.ROOT, "%02x", b & 255));
        return hex.toString();
    }

    public Release(byte[] data) throws Exception {
        require(data.length <= MAX_MANIFEST);
        int offset = 0;
        while (offset < data.length && data[offset] != '\n') offset++;
        require(offset > 0 && offset < data.length);
        Signature verifier = Signature.getInstance("SHA256withRSA");
        verifier.initVerify(KeyFactory.getInstance("RSA").generatePublic(
            new X509EncodedKeySpec(Base64.getDecoder().decode(KEY))));
        verifier.update(data, offset + 1, data.length - offset - 1);
        require(verifier.verify(Base64.getDecoder().decode(Arrays.copyOf(data, offset))));
        String[] lines = new String(data, offset + 1, data.length - offset - 1,
            StandardCharsets.UTF_8).split("\n", 6);
        require(lines.length == 6 && FORMAT.equals(lines[0]));
        code = Integer.parseInt(lines[1]);
        version = lines[2];
        require(code > 0 && validVersion(version));
        for (int i = 0; i < 2; i++) {
            String[] fields = lines[i+3].split(" ");
            require(fields.length == 2 && fields[1].matches("[0-9a-f]{64}"));
            sizes[i] = Integer.parseInt(fields[0]);
            require(sizes[i] > 0 && sizes[i] <= (i == 0 ? 64 : 4) * 1024 * 1024);
            hashes[i] = fields[1];
        }
        notes = lines[5].trim();
        require(!notes.isEmpty());
    }

    public static boolean validVersion(String s) {
        return s.matches("[0-9]{1,6}\\.[0-9]{1,6}\\.[0-9]{1,6}");
    }

    public static int compare(String a, String b) {
        String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < 3; i++) {
            int d = Integer.parseInt(x[i]) - Integer.parseInt(y[i]);
            if (d != 0) return d;
        }
        return 0;
    }

    public void check(File file, int i) throws Exception {
        require(file.length() == sizes[i] && hashes[i].equals(hash(file)));
        // Only parse ZIPs authenticated by the release signature.
        try (ZipFile zip = new ZipFile(file)) {
            ZipEntry prop = zip.getEntry("module.prop");
            require(prop != null && prop.getSize() <= 4096);
            Properties p = new Properties();
            try (InputStream in = zip.getInputStream(prop)) { p.load(in); }
            require((i == 0 ? "firetv_passthrough" : "firetv_native_pcm").equals(p.getProperty("id")));
            require(String.valueOf(code).equals(p.getProperty("versionCode")));
            String v = p.getProperty("version");
            require(version.equals(v) || (version + "-experimental").equals(v));
        }
    }

    // app_process loads this class from the installed module, never from a download.
    public static void main(String[] args) throws Exception {
        File dir = new File(args[0]);
        File manifest = new File(dir, "manifest");
        require(manifest.length() <= MAX_MANIFEST && hash(manifest).equals(args[1]));
        Release r = new Release(Files.readAllBytes(manifest.toPath()));
        require(r.code > Integer.parseInt(args[2]) && compare(r.version, args[3]) > 0);
        r.check(new File(dir, "main.zip"), 0);
        if ("pair".equals(args[4])) r.check(new File(dir, "pcm.zip"), 1);
        System.out.println(r.code);
    }
}
