package gg.vape.launcher;

import java.io.File;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/** JDK Attach API launcher; reflection keeps the launcher compatible with JDK 8. */
public final class LinuxInjector {
    public static void main(String[] arguments) {
        if (arguments.length < 1 || arguments.length > 2 || !arguments[0].matches("[1-9][0-9]*")) {
            System.err.println("Usage: Vape421Injector <pid> [path/to/libVape421Native.so]");
            System.exit(2);
        }
        try {
            File directory = new File(LinuxInjector.class.getProtectionDomain()
                    .getCodeSource().getLocation().toURI()).getParentFile();
            File library = (arguments.length == 2 ? new File(arguments[1])
                    : new File(directory, "libVape421Native.so")).getCanonicalFile();
            if (!library.isFile()) throw new IllegalArgumentException("Agent not found: " + library);
            Class<?> api = Class.forName("com.sun.tools.attach.VirtualMachine");
            Method detach = api.getMethod("detach");
            Object vm = api.getMethod("attach", String.class).invoke(null, arguments[0]);
            try {
                api.getMethod("loadAgentPath", String.class, String.class)
                        .invoke(vm, library.getPath(), "");
            } finally {
                detach.invoke(vm);
            }
            System.out.println("Agent loaded into PID " + arguments[0]
                    + "; bootstrap runs asynchronously. Check vape421-native.log beside the library.");
        } catch (Throwable error) {
            while (error instanceof InvocationTargetException && error.getCause() != null) {
                error = error.getCause();
            }
            System.err.println("Attach failed: " + error);
            System.err.println("Use a full JDK as the same user as Minecraft. The target must allow Attach API "
                    + "and dynamic agents. Alternatively add -agentpath:/absolute/path/libVape421Native.so "
                    + "to its JVM arguments before launch.");
            System.exit(1);
        }
    }
}
