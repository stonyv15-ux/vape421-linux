package gg.vape.runtime;

import static org.junit.Assert.*;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.objectweb.asm.*;
import org.objectweb.asm.tree.*;
import org.objectweb.asm.util.CheckClassAdapter;
import java.io.PrintWriter;
import java.io.StringWriter;

public class LinuxInputBridgeTest {
    @Test public void keepsExistingProfileKeysAcrossBothLwjglGenerations() {
        assertEquals(30, LinuxInputBridge.toLegacyKey(65));
        assertEquals(65, LinuxInputBridge.toGlfwKey(65));
        assertEquals(54, LinuxInputBridge.toLegacyKey(161));
        assertEquals(344, LinuxInputBridge.toGlfwKey(161));
        assertEquals(257, LinuxInputBridge.toGlfwKey(13));
        assertEquals(263, LinuxInputBridge.toGlfwKey(37));
        assertEquals(-1, LinuxInputBridge.toGlfwKey(0));
        assertEquals(0, LinuxInputBridge.toLegacyKey(-1));
        int token = LinuxInputBridge.mapKey(163, 0);
        assertEquals(163, LinuxInputBridge.mapKey(token, 3));
        assertEquals(65, LinuxInputBridge.mapKey(65, 2));
        assertEquals(0, LinuxInputBridge.mapKey(163, 2));
    }

    @Test public void preservesSignedMouseCoordinatesInNotificationFormat() {
        long packed = LinuxInputBridge.packCoordinates(-5, 1234);
        assertEquals(-5, (short)packed);
        assertEquals(1234, (short)(packed >>> 16));
    }

    @Test public void hooksBothEventQueueReturnBranchesWithoutChangingClassSchema() {
        byte[] original = eventSource();
        byte[] patched = LinuxInputBridge.instrument(original, "next", "()Z", "afterKeyboardNext", true);
        ClassNode before = read(original), after = read(patched);
        assertEquals(before.fields.size(), after.fields.size());
        assertEquals(before.methods.size(), after.methods.size());
        List<Integer> returns = new ArrayList<>();
        int callbacks = 0;
        for (AbstractInsnNode instruction : after.methods.get(0).instructions) {
            if (instruction.getOpcode() == Opcodes.IRETURN) {
                assertTrue(instruction.getPrevious() instanceof MethodInsnNode);
                returns.add(instruction.getOpcode());
            }
            if (instruction instanceof MethodInsnNode) {
                MethodInsnNode call = (MethodInsnNode)instruction;
                assertEquals("gg/vape/runtime/LinuxInputBridge", call.owner);
                assertEquals("afterKeyboardNext", call.name);
                assertEquals("(Z)Z", call.desc);
                callbacks++;
            }
        }
        assertEquals(2, callbacks);
        assertEquals(2, returns.size());
        StringWriter verification = new StringWriter();
        CheckClassAdapter.verify(new ClassReader(patched), false, new PrintWriter(verification));
        assertEquals("", verification.toString());
    }

    @Test public void insertsGlfwHookBeforePollingAndRejectsMissingMethods() {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V1_8, Opcodes.ACC_PUBLIC, "Fixture", null, "java/lang/Object", null);
        MethodVisitor poll = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC,
                "glfwPollEvents", "()V", null, null);
        poll.visitCode(); poll.visitInsn(Opcodes.RETURN); poll.visitMaxs(0, 0); poll.visitEnd();
        writer.visitEnd();
        byte[] patched = LinuxInputBridge.instrument(writer.toByteArray(), "glfwPollEvents", "()V", "beforeGlfwPoll", false);
        MethodInsnNode first = (MethodInsnNode)read(patched).methods.get(0).instructions.getFirst();
        assertEquals("beforeGlfwPoll", first.name);
        assertEquals("()V", first.desc);
        assertThrows(IllegalStateException.class, () -> LinuxInputBridge.instrument(
                eventSource(), "missing", "()Z", "afterKeyboardNext", true));
    }

    private static ClassNode read(byte[] bytes) {
        ClassNode node = new ClassNode(); new ClassReader(bytes).accept(node, 0); return node;
    }

    private static byte[] eventSource() {
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_FRAMES | ClassWriter.COMPUTE_MAXS);
        writer.visit(Opcodes.V1_8, Opcodes.ACC_PUBLIC, "Fixture", null, "java/lang/Object", null);
        MethodVisitor next = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC,
                "next", "()Z", null, null);
        next.visitCode(); next.visitInsn(Opcodes.ICONST_0);
        Label empty = new Label(); next.visitJumpInsn(Opcodes.IFEQ, empty);
        next.visitInsn(Opcodes.ICONST_1); next.visitInsn(Opcodes.IRETURN);
        next.visitLabel(empty); next.visitInsn(Opcodes.ICONST_0); next.visitInsn(Opcodes.IRETURN);
        next.visitMaxs(0, 0); next.visitEnd(); writer.visitEnd(); return writer.toByteArray();
    }
}
