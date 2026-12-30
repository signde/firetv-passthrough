import android.system.Os;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Fire OS tells Android that the HDMI sound output is gone when HDCP fails. While an
 * allowed player is in front and HDCP is the only reason for the mute, this tells
 * Android that it is there, and takes that back afterwards.
 * It does not follow each blanking by hdcp_guard: other apps check their DRM whenever
 * the output appears, which blanks again. The hardware mute does not depend on this program.
 * It ends by itself when the module, or the script whose PID it is given, is gone.
 * Correcting Android's setting at the end gets a limited number of tries.
 */
public class HdmiAudio {
    static final int HDMI = 0x400;
    static final int SETTLE = 6, LAST_TRIES = 60, GAP = 8;
    static final String STATE = "/sys/module/hdcp_guard/parameters/state";
    static final String SWITCH = "/sys/class/switch/hdmi_audio/state";
    static Object audio;
    static Method set, get;
    /**
     * Above 0 while Android's setting may still be ours, or in conflict with Fire OS's.
     * Also at the start, in case an earlier run was killed.
     */
    static int ours = SETTLE;
    /** Looks since the output was last wanted. Mode changes interrupt that for a moment. */
    static int gap = GAP;

    static String read(String f) throws Exception {
        return new String(Files.readAllBytes(Paths.get(f))).trim();
    }

    static boolean wanted() {
        try {
            String s = read(STATE);
            return s.startsWith("arm=1 ") && s.contains(" lease=1 ")
                && s.contains(" mask=8000000 ") && s.contains(" amask=4000000 ");
        } catch (Exception e) {
            return false;
        }
    }

    static boolean match(boolean on) throws Exception {
        if (((Integer) get.invoke(null, HDMI, "") == 1) == on) return true;
        ours = SETTLE;
        set.invoke(audio, HDMI, on ? 1 : 0, "", "", "android");
        System.out.println("hdmi audio " + on);
        return false;
    }

    /**
     * Fire OS can turn its own output on at any moment, also between our look at its
     * switch and our change. So Android is kept in line with the switch until it has
     * stayed that way for a while.
     */
    static void step(boolean on) throws Exception {
        if (on) {
            match(true);
        } else if (ours > 0) {
            if (match(read(SWITCH).equals("1"))) ours--;
        }
    }

    /** Looked up again after any error, because Android's audio service can restart. */
    static void connect() throws Exception {
        Object b = Class.forName("android.os.ServiceManager").getMethod("getService", String.class).invoke(null, "audio");
        audio = Class.forName("android.media.IAudioService$Stub")
            .getMethod("asInterface", Class.forName("android.os.IBinder")).invoke(null, b);
        set = audio.getClass().getMethod("setWiredDeviceConnectionState",
            int.class, int.class, String.class, String.class, String.class);
        get = Class.forName("android.media.AudioSystem")
            .getMethod("getDeviceConnectionState", int.class, String.class);
    }

    public static void main(String[] a) throws Exception {
        int parent = Integer.parseInt(a[0]), tries = 0;
        for (;;) {
            boolean run = Os.getppid() == parent && Files.exists(Paths.get(STATE));
            if (!run && (ours == 0 || ++tries > LAST_TRIES)) return;
            try {
                gap = wanted() ? 0 : Math.min(gap + 1, GAP);
                if (audio == null) connect();
                step(run && gap < GAP);
            } catch (Exception e) {
                audio = null;
            }
            Thread.sleep(500);
        }
    }
}
