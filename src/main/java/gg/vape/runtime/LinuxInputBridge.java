package gg.vape.runtime;

import gg.vape.input.GlfwToVirtualKeyCodeMap;
import gg.vape.input.KeyboardCodeUtil;
import java.awt.Robot;
import java.awt.Toolkit;
import java.awt.datatransfer.StringSelection;
import java.awt.event.InputEvent;
import java.lang.reflect.Method;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.atomic.AtomicIntegerArray;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;

/** Linux adapter. Virtual key numbers remain stable in existing saved profiles. */
public final class LinuxInputBridge {
    private static final String OWNER = "gg/vape/runtime/LinuxInputBridge";
    private static final AtomicIntegerArray keys = new AtomicIntegerArray(256);
    private static final Map<String, Callback> callbacks = new HashMap<>();
    private static volatile Class<?> glfw = findGlfw();
    private static volatile long window;
    private static volatile boolean focused;
    private static boolean installed;
    private static Robot robot;

    private LinuxInputBridge() {}

    private static Class<?> findGlfw() {
        try { return Class.forName("org.lwjgl.glfw.GLFW", false, LinuxInputBridge.class.getClassLoader()); }
        catch (ClassNotFoundException legacyRuntime) { return null; }
    }

    public static synchronized void install() {
        if (installed) return;
        ClassLoader loader = LinuxInputBridge.class.getClassLoader();
        try {
            glfw = Class.forName("org.lwjgl.glfw.GLFW", false, loader);
            redefine(glfw, "glfwPollEvents", "()V", "beforeGlfwPoll", false);
        } catch (ClassNotFoundException legacyRuntime) {
            try {
                redefine(Class.forName("org.lwjgl.input.Keyboard", false, loader),
                        "next", "()Z", "afterKeyboardNext", true);
                redefine(Class.forName("org.lwjgl.input.Mouse", false, loader),
                        "next", "()Z", "afterMouseNext", true);
            } catch (ClassNotFoundException missingLwjgl) {
                throw new IllegalStateException("Linux input requires LWJGL 2 or GLFW", missingLwjgl);
            }
        }
        installed = true;
    }

    private static void redefine(Class<?> target, String method, String descriptor,
                                 String callback, boolean atReturn) {
        byte[] original = NativeBridge.gcb(target);
        if (original == null) throw new IllegalStateException("Cannot capture " + target.getName());
        int result = NativeBridge.scb(target, instrument(original, method, descriptor, callback, atReturn));
        if (result != 0) throw new IllegalStateException("Cannot hook " + target.getName() + ": JVMTI " + result);
    }

    static byte[] instrument(byte[] original, final String name, final String descriptor,
                             final String callback, final boolean atReturn) {
        ClassReader reader = new ClassReader(original);
        ClassWriter writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
        final boolean[] found = {false};
        reader.accept(new ClassVisitor(Opcodes.ASM9, writer) {
            @Override public MethodVisitor visitMethod(int access, String methodName, String desc,
                                                       String signature, String[] exceptions) {
                MethodVisitor visitor = super.visitMethod(access, methodName, desc, signature, exceptions);
                if (!name.equals(methodName) || !descriptor.equals(desc)) return visitor;
                if ((access & (Opcodes.ACC_STATIC | Opcodes.ACC_NATIVE | Opcodes.ACC_ABSTRACT))
                        != Opcodes.ACC_STATIC) throw new IllegalStateException("Unsupported input method " + name);
                found[0] = true;
                return new MethodVisitor(Opcodes.ASM9, visitor) {
                    @Override public void visitCode() {
                        super.visitCode();
                        if (!atReturn) super.visitMethodInsn(Opcodes.INVOKESTATIC, OWNER, callback, "()V", false);
                    }
                    @Override public void visitInsn(int opcode) {
                        if (atReturn && opcode == Opcodes.IRETURN) {
                            super.visitMethodInsn(Opcodes.INVOKESTATIC, OWNER, callback, "(Z)Z", false);
                        }
                        super.visitInsn(opcode);
                    }
                };
            }
        }, 0);
        if (!found[0]) throw new IllegalStateException("Missing LWJGL method " + name + descriptor);
        return writer.toByteArray();
    }

    private static Object invoke(Class<?> owner, String name, Class<?>[] types, Object... arguments) {
        try {
            return owner.getMethod(name, types).invoke(null, arguments);
        } catch (ReflectiveOperationException error) {
            throw new IllegalStateException("LWJGL call failed: " + name, error);
        }
    }

    private static Class<?> legacy(String type) {
        try {
            return Class.forName("org.lwjgl." + type, false, LinuxInputBridge.class.getClassLoader());
        } catch (ClassNotFoundException error) {
            throw new IllegalStateException(error);
        }
    }

    private static Object legacyCall(String type, String method) {
        return invoke(legacy(type), method, new Class<?>[0]);
    }

    private static boolean notify(int message, long first, long second) {
        return NativeBridge.om(message, first, second);
    }

    private static void focus(boolean active) {
        if (focused == active) return;
        focused = active;
        if (!active) for (int key = 0; key < keys.length(); key++) keys.set(key, 0);
        notify(active ? 7 : 8, 0, 0);
    }

    private static void remember(int key, boolean pressed) {
        if (key > 0 && key < keys.length()) keys.set(key, pressed ? 256 : 0);
    }

    public static boolean afterKeyboardNext(boolean available) {
        focus((Boolean)legacyCall("opengl.Display", "isActive"));
        if (!available || !focused) return available;
        int legacyKey = (Integer)legacyCall("input.Keyboard", "getEventKey");
        int key = KeyboardCodeUtil.convertLegacyKeyCode(legacyKey);
        boolean pressed = (Boolean)legacyCall("input.Keyboard", "getEventKeyState");
        remember(key, pressed);
        boolean canceled = key != 0 && notify(pressed ? 256 : 257, key, (long)key << 16);
        char character = (Character)legacyCall("input.Keyboard", "getEventCharacter");
        if (pressed && character != 0) canceled |= notify(258, character, 0);
        return !canceled;
    }

    public static boolean afterMouseNext(boolean available) {
        focus((Boolean)legacyCall("opengl.Display", "isActive"));
        if (!available || !focused) return available;
        int x = (Integer)legacyCall("input.Mouse", "getEventX");
        int y = (Integer)legacyCall("opengl.Display", "getHeight")
                - 1 - (Integer)legacyCall("input.Mouse", "getEventY");
        boolean canceled = notify(512, 0, packCoordinates(x, y));
        int button = (Integer)legacyCall("input.Mouse", "getEventButton");
        if (button >= 0) canceled |= mouseButton(button,
                (Boolean)legacyCall("input.Mouse", "getEventButtonState"));
        int wheel = (Integer)legacyCall("input.Mouse", "getEventDWheel");
        if (wheel != 0) canceled |= notify(522, (long)wheel << 16, 0);
        return !canceled;
    }

    static long packCoordinates(int x, int y) {
        return (x & 0xffffL) | ((y & 0xffffL) << 16);
    }

    private static int mouseKey(int button) {
        return button == 0 ? 1 : button == 1 ? 2 : button == 2 ? 4
                : button == 3 ? 5 : button == 4 ? 6 : 0;
    }

    private static boolean mouseButton(int button, boolean pressed) {
        remember(mouseKey(button), pressed);
        if (button < 3) return notify(513 + button * 3 + (pressed ? 0 : 1), 0, 0);
        if (button < 5) return notify(pressed ? 523 : 524, (long)(button - 2) << 16, 0);
        return false;
    }

    /** Called by the instrumented GLFW poll on the game thread, before GLFW delivers events. */
    public static void beforeGlfwPoll() {
        if (window == 0) {
            long current = (Long)invoke(glfw, "glfwGetCurrentContext", new Class<?>[0]);
            if (current == 0) return;
            window = current;
            NativeBridge.wh(window);
            installCallback("Key", "(JIIII)V");
            installCallback("Char", "(JI)V");
            installCallback("MouseButton", "(JIII)V");
            installCallback("CursorPos", "(JDD)V");
            installCallback("Scroll", "(JDD)V");
            installCallback("WindowFocus", "(JZ)V");
        }
        focus((Integer)invoke(glfw, "glfwGetWindowAttrib", new Class<?>[]{long.class, int.class},
                window, 0x00020001) != 0);
        if (focused) {
            // Include keys held before attachment, and clear state after focus changes.
            for (int key = 0; key < 256; key++) {
                int glfwKey = toGlfwKey(key);
                if (glfwKey >= 0) remember(key, (Integer)invoke(glfw, "glfwGetKey",
                        new Class<?>[]{long.class, int.class}, window, glfwKey) != 0);
            }
        }
    }

    private static void installCallback(String kind, String descriptor) {
        try {
            ClassLoader parent = LinuxInputBridge.class.getClassLoader();
            Class<?> callbackInterface = Class.forName("org.lwjgl.glfw.GLFW" + kind + "CallbackI", true, parent);
            String internalName = OWNER + "$" + kind + "Adapter";
            ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
            writer.visit(Opcodes.V1_8, Opcodes.ACC_PUBLIC | Opcodes.ACC_FINAL,
                    internalName, null, "java/lang/Object", new String[]{Type.getInternalName(callbackInterface)});
            MethodVisitor init = writer.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
            init.visitCode(); init.visitVarInsn(Opcodes.ALOAD, 0);
            init.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
            init.visitInsn(Opcodes.RETURN); init.visitMaxs(0, 0); init.visitEnd();
            MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC, "invoke", descriptor, null, null);
            method.visitCode();
            int slot = 1;
            for (Type argument : Type.getArgumentTypes(descriptor)) {
                method.visitVarInsn(argument.getOpcode(Opcodes.ILOAD), slot);
                slot += argument.getSize();
            }
            method.visitMethodInsn(Opcodes.INVOKESTATIC, OWNER, "on" + kind, descriptor, false);
            method.visitInsn(Opcodes.RETURN); method.visitMaxs(0, 0); method.visitEnd(); writer.visitEnd();
            byte[] bytes = writer.toByteArray();
            Object adapter = new ClassLoader(parent) {
                Class<?> define() { return defineClass(internalName.replace('/', '.'), bytes, 0, bytes.length); }
            }.define().getDeclaredConstructor().newInstance();
            Object previous = glfw.getMethod("glfwSet" + kind + "Callback", long.class, callbackInterface)
                    .invoke(null, window, adapter);
            callbacks.put(kind, new Callback(adapter, previous,
                    callbackInterface.getMethod("invoke", toClasses(Type.getArgumentTypes(descriptor)))));
        } catch (ReflectiveOperationException error) {
            throw new IllegalStateException("Cannot install GLFW " + kind + " callback", error);
        }
    }

    private static Class<?>[] toClasses(Type[] types) {
        Class<?>[] result = new Class<?>[types.length];
        for (int index = 0; index < types.length; index++) {
            switch (types[index].getSort()) {
                case Type.LONG: result[index] = long.class; break;
                case Type.DOUBLE: result[index] = double.class; break;
                case Type.BOOLEAN: result[index] = boolean.class; break;
                default: result[index] = int.class;
            }
        }
        return result;
    }

    private static final class Callback {
        // The adapter must stay strongly reachable while GLFW owns its native callback address.
        final Object adapter;
        final Object previous;
        final Method invoke;
        Callback(Object adapter, Object previous, Method invoke) {
            this.adapter = adapter; this.previous = previous; this.invoke = invoke;
        }
    }

    private static void forward(String kind, Object... arguments) {
        Callback callback = callbacks.get(kind);
        if (callback == null || callback.previous == null) return;
        try { callback.invoke.invoke(callback.previous, arguments); }
        catch (ReflectiveOperationException error) { throw new IllegalStateException(error); }
    }

    public static void onKey(long handle, int key, int scan, int action, int mods) {
        int virtualKey = fromGlfwKey(key);
        remember(virtualKey, action != 0);
        if (virtualKey == 0 || !notify(action == 0 ? 257 : 256, virtualKey, (long)virtualKey << 16)) {
            forward("Key", handle, key, scan, action, mods);
        }
    }

    public static void onChar(long handle, int codepoint) {
        boolean canceled = false;
        for (char character : Character.toChars(codepoint)) canceled |= notify(258, character, 0);
        if (!canceled) forward("Char", handle, codepoint);
    }

    public static void onMouseButton(long handle, int button, int action, int mods) {
        if (!mouseButton(button, action != 0)) forward("MouseButton", handle, button, action, mods);
    }

    public static void onCursorPos(long handle, double x, double y) {
        // GLFW uses logical window coordinates; Win32 callbacks used framebuffer pixels.
        if (!notify(512, 0, packCoordinates((int)x, (int)y))) forward("CursorPos", handle, x, y);
    }

    public static void onScroll(long handle, double x, double y) {
        if (!notify(522, (long)(int)(y * 120) << 16, 0)) forward("Scroll", handle, x, y);
    }

    public static void onWindowFocus(long handle, boolean active) {
        focus(active);
        forward("WindowFocus", handle, active);
    }

    public static short keyState(int key) {
        if (key <= 0 || key >= 256) return 0;
        if (key == 16) return (short)(keyState(160) | keyState(161));
        if (key == 17) return (short)(keyState(162) | keyState(163));
        if (key == 18) return (short)(keyState(164) | keyState(165));
        if (glfw == null) {
            Class<?> display = legacy("opengl.Display");
            if (!(Boolean)invoke(display, "isCreated", new Class<?>[0])
                    || !(Boolean)invoke(display, "isActive", new Class<?>[0])) return 0;
            int mouse = key == 1 ? 0 : key == 2 ? 1 : key == 4 ? 2 : key == 5 ? 3 : key == 6 ? 4 : -1;
            if (mouse >= 0) return (short)((Boolean)invoke(legacy("input.Mouse"), "isButtonDown",
                    new Class<?>[]{int.class}, mouse) ? 256 : 0);
            int legacyKey = toLegacyKey(key);
            if (legacyKey > 0) return (short)((Boolean)invoke(legacy("input.Keyboard"), "isKeyDown",
                    new Class<?>[]{int.class}, legacyKey) ? 256 : 0);
        }
        if (!focused) return 0;
        return (short)keys.get(key);
    }

    static int toLegacyKey(int virtualKey) {
        for (int key = 1; key < 256; key++) {
            if (KeyboardCodeUtil.convertLegacyKeyCode(key) == virtualKey) return key;
        }
        return 0;
    }

    static int toGlfwKey(int virtualKey) {
        if (virtualKey == 13) return 257;
        for (int key = 32; key <= 348; key++) {
            if (fromGlfwKey(key) == virtualKey && virtualKey != 0) return key;
        }
        return -1;
    }

    static int fromGlfwKey(int key) {
        if ((key >= 48 && key <= 57) || (key >= 65 && key <= 90)) return key;
        if (key == 343) return 91;
        if (key == 347) return 92;
        if (key == 348) return 93;
        return key >= 0 && key <= 348 ? GlfwToVirtualKeyCodeMap.toVirtualKey(key) : 0;
    }

    public static int mapKey(int key, int mode) {
        // Event metadata and display names use virtual keys as portable scan tokens on Linux.
        if (mode == 0 || mode == 1 || mode == 3) return key & 0xff;
        if (mode == 2 && ((key >= 48 && key <= 90) || key == 32)) return key;
        return 0;
    }

    public static String keyName(long data) {
        int key = (int)(data >>> 16) & 0xff;
        if (glfw != null) {
            // Names are also requested on the bootstrap worker before hooks are installed.
            // Keep GLFW calls on the game thread and avoid initializing bundled LWJGL 2.
            if ((key >= 48 && key <= 57) || (key >= 65 && key <= 90)) return Character.toString((char)key);
            return key == 13 ? "Enter" : key == 27 ? "Escape" : key == 32 ? "Space"
                    : key == 160 ? "Left Shift" : key == 161 ? "Right Shift"
                    : key == 162 ? "Left Ctrl" : key == 163 ? "Right Ctrl"
                    : key == 164 ? "Left Alt" : key == 165 ? "Right Alt"
                    : key >= 112 && key <= 135 ? "F" + (key - 111) : "Key " + key;
        }
        int legacyKey = toLegacyKey(key);
        if (legacyKey > 0) return (String)invoke(legacy("input.Keyboard"), "getKeyName",
                new Class<?>[]{int.class}, legacyKey);
        return "Key " + key;
    }

    public static void copy(String text) {
        if (text != null) Toolkit.getDefaultToolkit().getSystemClipboard().setContents(new StringSelection(text), null);
    }

    public static synchronized void sendMouse(int mask, int message) {
        if (!focused) return;
        int button = message == 513 || message == 514 ? 1
                : message == 516 || message == 517 ? 3 : message == 519 || message == 520 ? 2 : 0;
        if (button == 0) throw new IllegalArgumentException("Unsupported mouse message: " + message);
        try {
            if (robot == null) robot = new Robot();
            int buttons = InputEvent.getMaskForButton(button);
            if (message == 513 || message == 516 || message == 519) robot.mousePress(buttons);
            else robot.mouseRelease(buttons);
        } catch (java.awt.AWTException error) {
            throw new IllegalStateException("Desktop session does not support synthetic mouse input", error);
        }
    }
}
