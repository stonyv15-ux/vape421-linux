package gg.vape.runtime;

import java.lang.reflect.Method;

/** Only in the native smoke fixture's classpath; never packaged in the product. */
public final class NativeBridge {
    public static native int scb(Class<?> type, byte[] bytes);
    public static native void smd(int mask, int message);
    public static native short gks(int key);
    public static native String gkn(long data);
    public static native int mvk(int key, int mode);
    public static native void cpy(String text);
    public static native byte[] gcb(Class<?> type);
    public static native byte[] gfb(String path);
    public static native void trs(int step);
    public static native Object inv(Method method, Object target, Object... arguments);
    public static native String gat();
    public static native int dsv2(int index, String text, double x, double y, int color, float scale);
    public static native int ss_2(String value);
    public static native int mfv2(int index, int style, String text);
    public static native void ss(String value);
    public static native void sce(String text);
    public static boolean om(int code, long first, long second) { return false; }
    public static void wh(long handle) {}

    public static void start() {
        try {
            Class<?> probe = Class.forName("AgentSmoke$Probe");
            byte[] bytes = gcb(probe);
            if (bytes == null || bytes.length < 8 || bytes[0] != (byte)0xca) {
                throw new AssertionError("Class capture failed");
            }
            // Change answer() from 42 to 43 without adding fields or methods.
            boolean changed = false;
            for (int index = 0; index < bytes.length - 2; index++) {
                if (bytes[index] == 0x10 && bytes[index + 1] == 42 && bytes[index + 2] == (byte)0xac) {
                    bytes[index + 1] = 43;
                    changed = true;
                    break;
                }
            }
            if (!changed || scb(probe, bytes) != 0 || !Integer.valueOf(43).equals(probe.getMethod("answer").invoke(null))) {
                throw new AssertionError("Class redefine failed");
            }
            if (!Integer.valueOf(42).equals(inv(probe.getMethod("add", int.class),
                    probe.getDeclaredConstructor().newInstance(), 40))) throw new AssertionError("JNI invocation failed");
            if (gfb("resources/english.properties.txt") == null) throw new AssertionError("Embedded resources unavailable");
            if (!"0".equals(gat())) throw new AssertionError("Standalone token mismatch");
            if (mvk(65, 0) != 65) throw new AssertionError("Linux input adapter was not linked");
            trs(1);
            System.setProperty("vape421.smoke", "passed");
        } catch (Throwable error) {
            error.printStackTrace();
            System.setProperty("vape421.smoke", error.toString());
        }
    }
}
