# Linux JNI/JVMTI agent

Build the complete bundle from the project root with JDK 17:

```sh
./gradlew build verifyInjectionPayload prepareInjectionBundle
ctest --test-dir build/native --output-on-failure
```

For native-only development, first build the injection JAR, then pass its
absolute path and a full JDK to CMake:

```sh
cmake -S native -B build/native -DCMAKE_BUILD_TYPE=Release \
  -DVAPE421_JAVA_HOME="$JAVA_HOME" \
  -DVAPE421_PRODUCT_JAR="$PWD/build/libs/vape421-linux-4.21-linux-injection.jar"
cmake --build build/native --parallel
ctest --test-dir build/native --output-on-failure
```

The `dist/` directory contains `libVape421Native.so`, `Vape421Injector`, and
`Vape421Injector.jar`. Keep the launcher JAR and script together. Run
`./Vape421Injector <minecraft-jvm-pid>` as the same desktop user, or launch the
game with `-agentpath:/absolute/path/to/libVape421Native.so`.

The library embeds the Java payload in its ELF read-only data section. It
extracts the payload into a private temporary directory and removes it when
the JVM exits. `Agent_OnLoad` waits for VM initialization; `Agent_OnAttach`
starts the worker in an existing JVM. The daemon worker finds the Minecraft
client/render thread and loads through its classloader, with vanilla,
Forge, and Fabric loader handling. Repeated attachment does not start another
bootstrap. Initialization is asynchronous; inspect `vape421-native.log` beside
the library and the target JVM's stderr for its result.

The JNI/JVMTI bridge provides class capture, redefinition, resource loading,
and native invocation. Linux input hooks LWJGL 2 event queues or installs GLFW
callbacks at the next `glfwPollEvents()` call on the game thread. Original
GLFW callbacks receive events the client does not cancel. Existing key-bind
values are preserved. AWT clipboard and mouse generation need a graphical
desktop session; X11/XWayland was the intended input path, and native Wayland
has not been verified.

The Linux loader uses the existing standalone token `"0"`. It does not provide
the original external controller's named-memory/socket handoff.
