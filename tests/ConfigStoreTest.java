import com.borderlands.recomp.ConfigStore;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Offline unit tests for ConfigStore (borderlands.toml parsing, presets, and preservation).
 */
public final class ConfigStoreTest {
    public static void main(String[] args) throws Exception {
        File tmpRoot = Files.createTempDirectory("config-store-test").toFile();
        try {
            testDefaultsWhenMissing(tmpRoot);
            testParseAllKeysAndInlineComments(tmpRoot);
            testRenderScaleSanitize();
            testInvalidValuesFallback(tmpRoot);
            testAllPresets();
            testSaveCreatesHomeDir(tmpRoot);
            testSavePreservesCommentsCustomKeysAndDeduplicates(tmpRoot);
            testSaveOverwritesReadOnlyToml(tmpRoot);
            testSaveLeavesNoTempOrBackupOnSuccess(tmpRoot);
            testReplaceFileFallbackSucceedsWithoutArtifacts(tmpRoot);
            testReplaceFileRestoresOriginalOnFallbackFailure(tmpRoot);
            System.out.println("ALL ConfigStoreTest CHECKS PASSED");
        } finally {
            deleteRecursive(tmpRoot);
        }
    }

    private static void testDefaultsWhenMissing(File tmpRoot) {
        ConfigStore s = ConfigStore.load(new File(tmpRoot, "does-not-exist"));
        assertEq(true, s.rbSwap, "default rbSwap");
        assertEq(true, s.noMsaa, "default noMsaa");
        assertEq("fast", s.readbackResolve, "default readbackResolve");
        assertEq(false, s.asyncShaders, "default asyncShaders");
        assertEq(-1, s.pipelineThreads, "default pipelineThreads");
        assertEq(false, s.threadPlacement, "default threadPlacement");
        assertEq(false, s.introSkip, "default introSkip");
        assertEq(false, s.newGameIntroSkip, "default newGameIntroSkip");
        assertEq(false, s.perfBaseline, "default perfBaseline");
        // No-TOML defaults must equal the Balanced preset field-for-field, so
        // a fresh home boots in the same working state as a saved Balanced
        // config (launcher field defaults vs the "balanced" applyPreset branch).
        ConfigStore balanced = new ConfigStore();
        balanced.applyPreset("balanced");
        assertEq(balanced.rbSwap, s.rbSwap, "default==balanced rbSwap");
        assertEq(balanced.noMsaa, s.noMsaa, "default==balanced noMsaa");
        assertEq(balanced.readbackResolve, s.readbackResolve, "default==balanced readback");
        assertEq(balanced.asyncShaders, s.asyncShaders, "default==balanced asyncShaders");
        assertEq(balanced.pipelineThreads, s.pipelineThreads, "default==balanced pipelineThreads");
        assertEq(balanced.threadPlacement, s.threadPlacement, "default==balanced threadPlacement");
        assertEq(balanced.atalhoResolve, s.atalhoResolve, "default==balanced atalhoResolve");
        assertEq(balanced.performanceHints, s.performanceHints, "default==balanced performanceHints");
        assertEq(balanced.rtAlign16, s.rtAlign16, "default==balanced rtAlign16");
        assertEq(balanced.atalhoRgba16f, s.atalhoRgba16f, "default==balanced atalhoRgba16f");
        assertEq(balanced.atalhoPartialStampOnly, s.atalhoPartialStampOnly,
                "default==balanced atalhoPartialStampOnly");
        assertEq(balanced.descriptorMemoCapacity, s.descriptorMemoCapacity,
                "default==balanced descriptorMemoCapacity");
        assertEq(balanced.constantDedupCache, s.constantDedupCache,
                "default==balanced constantDedupCache");
        assertEq(balanced.renderScalePct, s.renderScalePct, "default==balanced renderScalePct");
        assertEq(100, s.renderScalePct, "default renderScalePct is native 100");
        assertEq(balanced.ue3DrawDistanceScale, s.ue3DrawDistanceScale,
                "default==balanced ue3DrawDistanceScale");
        assertEq(balanced.ue3DetailMode, s.ue3DetailMode, "default==balanced ue3DetailMode");
        assertEq(balanced.ue3DynamicShadows, s.ue3DynamicShadows,
                "default==balanced ue3DynamicShadows");
        assertEq(balanced.ue3PostProcessing, s.ue3PostProcessing,
                "default==balanced ue3PostProcessing");
        assertEq(balanced.ue3ParticleLodBias, s.ue3ParticleLodBias,
                "default==balanced ue3ParticleLodBias");
        assertEq(balanced.audioMaxqframes, s.audioMaxqframes, "default==balanced audioMaxqframes");
        assertEq(balanced.audioBombaCola, s.audioBombaCola, "default==balanced audioBombaCola");
        assertEq(balanced.audioDeviceFrames, s.audioDeviceFrames,
                "default==balanced audioDeviceFrames");
        assertEq(balanced.audioLowLatency, s.audioLowLatency, "default==balanced audioLowLatency");
        assertEq(balanced.audioGainPct, s.audioGainPct, "default==balanced audioGainPct");
    }

    private static void testParseAllKeysAndInlineComments(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "parse-all");
        home.mkdirs();
        Files.writeString(new File(home, ConfigStore.FILE_NAME).toPath(),
                "gpu_cor_presenta_rb_swap = false # comment\n"
                + "gpu_sin_msaa = false\n"
                + "readback_resolve = 'none' # inline\n"
                + "async_shader_compilation = true\n"
                + "vulkan_pipeline_creation_threads = 4 # threads\n"
                + "bl_thread_placement = true\n"
                + "bl_intro_skip = false\n"
                 + "bl_intro_frameskip = true\n"
                + "perf_baseline = true\n"
                + "gpu_escala_render = 75 # percent\n",
                StandardCharsets.UTF_8);

        ConfigStore s = ConfigStore.load(home);
        assertEq(false, s.rbSwap, "rbSwap");
        assertEq(false, s.noMsaa, "noMsaa");
        assertEq("none", s.readbackResolve, "readbackResolve");
        assertEq(true, s.asyncShaders, "asyncShaders");
        assertEq(4, s.pipelineThreads, "pipelineThreads");
        assertEq(true, s.threadPlacement, "threadPlacement");
        assertEq(false, s.introSkip, "introSkip");
        assertEq(true, s.newGameIntroSkip, "newGameIntroSkip");
        assertEq(true, s.perfBaseline, "perfBaseline");
        assertEq(75, s.renderScalePct, "renderScalePct parses gpu_escala_render");
    }

    private static void testRenderScaleSanitize() {
        assertEq(100, ConfigStore.sanitizeRenderScalePct(100), "100 stays native");
        assertEq(100, ConfigStore.sanitizeRenderScalePct(200), "above-native snaps to 100");
        assertEq(75, ConfigStore.sanitizeRenderScalePct(75), "75 stays");
        assertEq(75, ConfigStore.sanitizeRenderScalePct(80), "80 snaps to 75");
        assertEq(50, ConfigStore.sanitizeRenderScalePct(50), "50 stays");
        assertEq(50, ConfigStore.sanitizeRenderScalePct(62), "62 snaps to 50");
        assertEq(100, ConfigStore.sanitizeRenderScalePct(0), "0 falls back to native");
        assertEq(100, ConfigStore.sanitizeRenderScalePct(-25), "negative falls back to native");
    }

    private static void testInvalidValuesFallback(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "invalid-vals");
        home.mkdirs();
        Files.writeString(new File(home, ConfigStore.FILE_NAME).toPath(),
                "readback_resolve = \"bogus\"\n"
                + "vulkan_pipeline_creation_threads = notanumber\n",
                StandardCharsets.UTF_8);

        ConfigStore s = ConfigStore.load(home);
        assertEq("fast", s.readbackResolve, "invalid readback falls back to fast");
        assertEq(-1, s.pipelineThreads, "invalid threads falls back to -1");
    }

    private static void testAllPresets() {
        ConfigStore s = new ConfigStore();

        s.applyPreset("performance");
        assertEq(75, s.renderScalePct, "perf renderScalePct uses 75 after menu re-screen");
        assertEq(true, s.rbSwap, "perf rbSwap");
        assertEq(true, s.noMsaa, "perf noMsaa");
        assertEq("fast", s.readbackResolve, "perf readback");
        assertEq(false, s.asyncShaders, "perf asyncShaders");
        assertEq(-1, s.pipelineThreads, "perf threads");
        assertEq(false, s.threadPlacement, "perf threadPlacement");

        s.applyPreset("compatibility");
        assertEq(true, s.rbSwap, "compat rbSwap");
        assertEq(false, s.noMsaa, "compat noMsaa");
        assertEq("full", s.readbackResolve, "compat readback");
        assertEq(false, s.asyncShaders, "compat asyncShaders");
        assertEq(0, s.pipelineThreads, "compat threads");
        assertEq(false, s.threadPlacement, "compat threadPlacement");

        s.applyPreset("balanced");
        assertEq(true, s.rbSwap, "bal rbSwap");
        assertEq(true, s.noMsaa, "bal noMsaa");
        assertEq("fast", s.readbackResolve, "bal readback");
        assertEq(false, s.asyncShaders, "bal asyncShaders");
        assertEq(-1, s.pipelineThreads, "bal threads");
        assertEq(false, s.threadPlacement, "bal threadPlacement");
    }

    private static void testSaveCreatesHomeDir(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "nested/new-home");
        ConfigStore s = new ConfigStore();
        s.applyPreset("compatibility");
        s.save(home);

        File toml = new File(home, ConfigStore.FILE_NAME);
        assertTrue(toml.isFile(), "toml created");
        ConfigStore reloaded = ConfigStore.load(home);
        assertEq("full", reloaded.readbackResolve, "reloaded compat readback");
        assertEq(0, reloaded.pipelineThreads, "reloaded compat threads");
        assertEq(false, reloaded.introSkip, "reloaded default introSkip");
        assertEq(false, reloaded.newGameIntroSkip, "reloaded default newGameIntroSkip");
    }

    private static void testSavePreservesCommentsCustomKeysAndDeduplicates(File tmpRoot)
            throws Exception {
        File home = new File(tmpRoot, "preserve");
        home.mkdirs();
        File toml = new File(home, ConfigStore.FILE_NAME);
        Files.writeString(toml.toPath(),
                "# Header comment\n"
                + "[section]\n"
                + "custom_flag = true\n"
                + "readback_resolve = \"full\"\n"
                + "readback_resolve = \"fast\"\n",
                StandardCharsets.UTF_8);

        ConfigStore s = ConfigStore.load(home);
        s.readbackResolve = "none";
        s.save(home);

        String content = Files.readString(toml.toPath(), StandardCharsets.UTF_8);
        assertTrue(content.contains("# Header comment"), "comment preserved");
        assertTrue(content.contains("[section]"), "section preserved");
        assertTrue(content.contains("custom_flag = true"), "custom key preserved");

        int first = content.indexOf("readback_resolve = \"none\"");
        int second = content.indexOf("readback_resolve =", first + 1);
        assertTrue(first >= 0, "updated key present");
        assertEq(-1, second, "duplicate key removed");
    }

    private static void testSaveOverwritesReadOnlyToml(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "readonly");
        home.mkdirs();
        File toml = new File(home, ConfigStore.FILE_NAME);
        Files.writeString(toml.toPath(), "readback_resolve = \"fast\"\n", StandardCharsets.UTF_8);
        toml.setWritable(false);

        ConfigStore s = ConfigStore.load(home);
        s.readbackResolve = "none";
        s.save(home);

        ConfigStore reloaded = ConfigStore.load(home);
        assertEq("none", reloaded.readbackResolve, "overwrote read-only toml");
    }

    private static void testSaveLeavesNoTempOrBackupOnSuccess(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "clean");
        ConfigStore s = new ConfigStore();
        s.save(home);
        assertTrue(new File(home, ConfigStore.FILE_NAME).isFile(), "toml exists");
        assertTrue(!new File(home, ConfigStore.FILE_NAME + ".tmp").exists(), "no .tmp left");
        assertTrue(!new File(home, ConfigStore.FILE_NAME + ".bak").exists(), "no .bak left");
    }

    private static void testReplaceFileFallbackSucceedsWithoutArtifacts(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "fallback-ok");
        home.mkdirs();
        File target = new File(home, ConfigStore.FILE_NAME);
        File tmp = new File(home, ConfigStore.FILE_NAME + ".tmp");
        Files.writeString(target.toPath(), "old\n", StandardCharsets.UTF_8);
        Files.writeString(tmp.toPath(), "new\n", StandardCharsets.UTF_8);

        // Simulate a filesystem where renameTo fails if destination exists.
        ConfigStore.replaceFile(tmp, target, (from, to) -> !to.exists() && from.renameTo(to));

        assertEq("new\n", Files.readString(target.toPath(), StandardCharsets.UTF_8), "new content installed");
        assertTrue(!tmp.exists(), "no .tmp left");
        assertTrue(!new File(home, ConfigStore.FILE_NAME + ".bak").exists(), "no .bak left");
    }

    private static void testReplaceFileRestoresOriginalOnFallbackFailure(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "fallback-fail");
        home.mkdirs();
        File target = new File(home, ConfigStore.FILE_NAME);
        File tmp = new File(home, ConfigStore.FILE_NAME + ".tmp");
        Files.writeString(target.toPath(), "original\n", StandardCharsets.UTF_8);
        Files.writeString(tmp.toPath(), "new\n", StandardCharsets.UTF_8);

        boolean threw = false;
        try {
            // Deny any rename from tmp, while allowing target <-> backup renames.
            ConfigStore.replaceFile(tmp, target, (from, to) -> !from.equals(tmp) && from.renameTo(to));
        } catch (java.io.IOException expected) {
            threw = true;
        }
        assertTrue(threw, "replaceFile must throw on failure");
        assertTrue(target.isFile(), "original file must be restored on failure");
        assertEq("original\n", Files.readString(target.toPath(), StandardCharsets.UTF_8),
                "original content preserved on failure");
        assertTrue(!tmp.exists(), "no .tmp left after failure");
        assertTrue(!new File(home, ConfigStore.FILE_NAME + ".bak").exists(), "no .bak left after failure");
    }

    private static void assertEq(Object expected, Object actual, String msg) {
        if (!expected.equals(actual)) {
            throw new AssertionError(msg + ": expected=" + expected + " actual=" + actual);
        }
    }

    private static void assertTrue(boolean cond, String msg) {
        if (!cond) {
            throw new AssertionError("Expected true: " + msg);
        }
    }

    private static void deleteRecursive(File f) {
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) {
                    deleteRecursive(c);
                }
            }
        }
        f.delete();
    }
}
