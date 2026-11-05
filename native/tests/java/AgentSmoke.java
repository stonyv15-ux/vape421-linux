import java.lang.management.ManagementFactory;

public final class AgentSmoke {
    public static final class Probe {
        public static int answer() { return 42; }
        public int add(int value) { return value + 2; }
    }

    public static void main(String[] args) throws Exception {
        Thread.currentThread().setName("Client thread");
        System.out.println("READY " + ManagementFactory.getRuntimeMXBean().getName().split("@")[0]);
        System.out.flush();
        long deadline = System.currentTimeMillis() + 30000;
        while (System.currentTimeMillis() < deadline) {
            String result = System.getProperty("vape421.smoke");
            if (result != null) {
                if (!"passed".equals(result)) throw new AssertionError(result);
                System.out.println("SMOKE PASSED");
                return;
            }
            Thread.sleep(25);
        }
        throw new AssertionError("Agent bootstrap timed out");
    }
}
