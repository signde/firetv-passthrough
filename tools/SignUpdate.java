import net.signde.firetvav.Release;
import java.io.*;
import java.nio.file.*;
import java.security.*;
import java.util.*;
import static java.nio.charset.StandardCharsets.UTF_8;

public class SignUpdate {
    public static void main(String[] args) throws Exception {
        Properties p = new Properties();
        try (InputStream in = Files.newInputStream(Paths.get("modules/main/module.prop"))) { p.load(in); }
        String version = p.getProperty("version").replaceFirst("-experimental$", "");
        File main = new File("dist/firetv-av-v" + version + ".zip");
        File pcm = new File("dist/firetv-av-native-pcm-v" + version + ".zip");
        String body = Release.FORMAT + "\n" + p.getProperty("versionCode") + "\n" + version + "\n"
            + main.length() + " " + Release.hash(main) + "\n"
            + pcm.length() + " " + Release.hash(pcm) + "\n"
            + Files.readString(Paths.get(args[0]), UTF_8).trim() + "\n";
        char[] password = Files.readString(Paths.get(System.getenv("FTAV_PASSWORD_FILE"))).trim().toCharArray();
        KeyStore store = KeyStore.getInstance(new File(System.getenv("FTAV_KEYSTORE")), password);
        Signature signer = Signature.getInstance("SHA256withRSA");
        signer.initSign((PrivateKey) store.getKey(System.getenv("FTAV_KEY_ALIAS"), password));
        signer.update(body.getBytes(UTF_8));
        byte[] manifest = (Base64.getEncoder().encodeToString(signer.sign()) + "\n" + body).getBytes(UTF_8);
        Release release = new Release(manifest);
        release.check(main, 0);
        release.check(pcm, 1);
        Files.write(Paths.get("dist/firetv-av-update.txt"), manifest);
        System.out.println("Verified both archives and signed v" + version);
    }
}
