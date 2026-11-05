# Vape 4.21 Linux

Linux port of the recovered Vape 4.21 Java client, with a JNI/JVMTI agent,
JDK Attach API launcher, and GLFW/LWJGL input integration.

This standalone repository contains the Java source and Linux build targets.
It is based on [OpenVapeCN/VapeV4.21](https://github.com/OpenVapeCN/VapeV4.21),
upstream commit `379f514`, with the Linux port applied. The upstream CC0 license
is preserved in [LICENSE](LICENSE); third-party dependencies retain their own licenses.

## Build

Use 64-bit Linux with a full JDK 17, CMake 3.21+, GCC or Clang, make, and Python 3.
The Gradle wrapper uses Gradle 8.8. The Java payload targets Java 8 bytecode.

```sh
export JAVA_HOME=/path/to/jdk-17
./gradlew build verifyInjectionPayload prepareInjectionBundle
ctest --test-dir build/native --output-on-failure
```

The output in `build/injection/` contains:

- `libVape421Native.so` with the Java payload embedded
- `Vape421Injector` shell launcher
- `Vape421Injector.jar`
- `README.md` with native agent details

Build the native library on a distribution compatible with the target JVM's
C runtime. The previously tested Alpine/musl binary is not a glibc distribution build.

## Run

Launch Minecraft in a graphical desktop session, then attach as the same user:

```sh
build/injection/Vape421Injector <minecraft-jvm-pid>
```

Alternatively, add this JVM argument in the Minecraft launcher:

```text
-agentpath:/absolute/path/to/build/injection/libVape421Native.so
```

Use a full JDK for the injector. For a Java 8 injector, set `JAVA_HOME` so the
launcher can find `tools.jar`. Live attachment requires an enabled Attach API;
use startup loading if the target JVM disables dynamic agents. The target JVM
and native library must have matching architecture.

Input uses GLFW callbacks or LWJGL 2 event queues. Clipboard access and generated
mouse input use Java AWT; use X11 or XWayland for desktop input. Native Wayland
input has not been verified. The standalone loader uses token `"0"`; features
that require the original controller/service still require that service.

## Validation

The port was built and run in a visible Alpine Linux VM using OpenJDK 21 and
Minecraft 1.21.11 vanilla. Startup loading and live attachment completed, and
the Vape GUI rendered in a Creative superflat world with structures disabled.
Render distance was saved as 2 and simulation distance as 5.

Java tests and JNI/JVMTI smoke tests passed. The latter exercise both startup
loading and live attachment with `-Xcheck:jni`, resource loading, class capture,
class redefinition, and JNI invocation. This does not establish that every
module, Minecraft version, or desktop compositor works.

The [Linux CI workflow](.github/workflows/ci.yml) rebuilds the source, runs the
tests, and uploads the Linux injection bundle. See [native/README.md](native/README.md)
for native-only build commands and agent behavior.
