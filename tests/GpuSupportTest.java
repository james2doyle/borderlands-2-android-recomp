import com.borderlands.recomp.GpuSupport;

/**
 * Offline unit tests for GpuSupport (Adreno detection & first-run prompt decision).
 */
public final class GpuSupportTest {
    public static void main(String[] args) {
        testAdrenoDetection();
        testFirstRunPromptDecision();
        System.out.println("ALL GpuSupportTest CHECKS PASSED");
    }

    private static void testAdrenoDetection() {
        assertEq(true, GpuSupport.isAdrenoDevice(true, null, null), "kgsl node -> adreno");
        assertEq(true, GpuSupport.isAdrenoDevice(false, "Adreno (TM) 660", "Qualcomm"),
                "Adreno renderer");
        assertEq(true, GpuSupport.isAdrenoDevice(false, "Turnip Adreno 740", "Mesa"),
                "Turnip renderer");
        assertEq(true, GpuSupport.isAdrenoDevice(false, "FD650", "Qualcomm"),
                "Qualcomm vendor");
        assertEq(false, GpuSupport.isAdrenoDevice(false, "Mali-G715", "ARM"),
                "Mali -> non-adreno");
        assertEq(false, GpuSupport.isAdrenoDevice(false, "Xclipse 940", "Samsung"),
                "Xclipse -> non-adreno");
        assertEq(false, GpuSupport.isAdrenoDevice(false, "PowerVR Rogue", "Imagination"),
                "PowerVR -> non-adreno");
        assertEq(false, GpuSupport.isAdrenoDevice(false, null, null),
                "null/unknown -> non-adreno");
    }

    private static void testFirstRunPromptDecision() {
        assertEq(GpuSupport.FirstRunPrompt.UNSUPPORTED_GPU,
                GpuSupport.decideFirstRunPrompt(false, false, false, false),
                "first run non-adreno -> unsupported");
        assertEq(GpuSupport.FirstRunPrompt.ADRENO_DRIVER_SETUP,
                GpuSupport.decideFirstRunPrompt(false, false, true, false),
                "first run adreno without driver -> driver setup");
        assertEq(GpuSupport.FirstRunPrompt.NONE,
                GpuSupport.decideFirstRunPrompt(false, false, true, true),
                "adreno with driver already installed -> none");
        assertEq(GpuSupport.FirstRunPrompt.NONE,
                GpuSupport.decideFirstRunPrompt(false, true, false, false),
                "already handled non-adreno -> none");
        assertEq(GpuSupport.FirstRunPrompt.NONE,
                GpuSupport.decideFirstRunPrompt(false, true, true, false),
                "already handled adreno -> none");
        assertEq(GpuSupport.FirstRunPrompt.NONE,
                GpuSupport.decideFirstRunPrompt(true, false, true, false),
                "force reimport -> none");
        assertEq(GpuSupport.FirstRunPrompt.NONE,
                GpuSupport.decideFirstRunPrompt(true, false, false, false),
                "force reimport non-adreno -> none");
    }

    private static void assertEq(Object expected, Object actual, String label) {
        if (!expected.equals(actual)) {
            throw new AssertionError(label + ": expected=" + expected + " actual=" + actual);
        }
    }
}
