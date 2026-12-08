import com.borderlands.recomp.ConfigStore;
import com.borderlands.recomp.XdvdfsExtractor;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Offline unit tests for XdvdfsExtractor.
 */
public final class XdvdfsExtractorTest {
    private static final int SECTOR = 2048;
    private static final byte[] MAGIC =
            "MICROSOFT*XBOX*MEDIA".getBytes(StandardCharsets.US_ASCII);

    public static void main(String[] args) throws Exception {
        File tmpRoot = Files.createTempDirectory("xdvdfs-test").toFile();
        try {
            testExtractAndVerify(tmpRoot, 0x00000000L, "xiso");
            testExtractAndVerify(tmpRoot, 0x0FD90000L, "xgd2");
            testWrongSha256Rejected(tmpRoot);
            testPathTraversalRejected(tmpRoot);
            testCancellation(tmpRoot);
            testIsGameInstalledEdgeCases(tmpRoot);
            testCheckFreeSpace();
            testFinalizeInstallFresh(tmpRoot);
            testFinalizeInstallReplacesReadOnly(tmpRoot);
            testConfigStoreRoundTripAndPresets(tmpRoot);
            System.out.println("ALL XdvdfsExtractorTest CHECKS PASSED");
        } finally {
            deleteRecursive(tmpRoot);
        }
    }

    private static void testExtractAndVerify(File tmpRoot, long partOffset, String label)
            throws Exception {
        byte[] xexData = ("FAKE-XEX-PAYLOAD-" + label).getBytes(StandardCharsets.UTF_8);
        byte[] mapData = ("FAKE-MAP-PAYLOAD-" + label).getBytes(StandardCharsets.UTF_8);
        String expectedSha = sha256Hex(xexData);

        File iso = new File(tmpRoot, label + ".iso");
        buildSyntheticIso(iso, partOffset, xexData, mapData, "test.xxx");

        File outDir = new File(tmpRoot, "out-" + label);
        try (RandomAccessFile raf = new RandomAccessFile(iso, "r");
             FileChannel ch = raf.getChannel()) {
            XdvdfsExtractor.ExtractionPlan plan = XdvdfsExtractor.inspect(ch, expectedSha);
            assertEq(partOffset, plan.partitionOffset, label + " partitionOffset");
            assertEq(2, plan.files.size(), label + " file count");
            assertEq((long) (xexData.length + mapData.length), plan.totalBytes, label + " totalBytes");

            XdvdfsExtractor.extract(ch, plan, outDir, new AtomicBoolean(false), null);
        }

        assertTrue(XdvdfsExtractor.isGameInstalled(outDir), label + " isGameInstalled");
        byte[] gotXex = Files.readAllBytes(new File(outDir, "default.xex").toPath());
        byte[] gotMap = Files.readAllBytes(
                new File(outDir, "WillowGame/test.xxx").toPath());
        assertEq(new String(xexData, StandardCharsets.UTF_8),
                new String(gotXex, StandardCharsets.UTF_8), label + " xex content");
        assertEq(new String(mapData, StandardCharsets.UTF_8),
                new String(gotMap, StandardCharsets.UTF_8), label + " map content");
    }

    private static void testWrongSha256Rejected(File tmpRoot) throws Exception {
        File iso = new File(tmpRoot, "wrong.iso");
        buildSyntheticIso(iso, 0L, "WRONG".getBytes(StandardCharsets.UTF_8),
                "MAP".getBytes(StandardCharsets.UTF_8), "a.xxx");
        try (RandomAccessFile raf = new RandomAccessFile(iso, "r");
             FileChannel ch = raf.getChannel()) {
            try {
                XdvdfsExtractor.inspect(ch, XdvdfsExtractor.EXPECTED_XEX_SHA256);
                throw new AssertionError("Expected InvalidIsoException for wrong SHA-256");
            } catch (XdvdfsExtractor.InvalidIsoException expected) {
                assertTrue(expected.getMessage().contains("Unsupported"), "error message");
            }
        }
    }

    private static void testPathTraversalRejected(File tmpRoot) throws Exception {
        File iso = new File(tmpRoot, "evil.iso");
        buildSyntheticIso(iso, 0L, "XEX".getBytes(StandardCharsets.UTF_8),
                "EVIL".getBytes(StandardCharsets.UTF_8), "../evil");
        try (RandomAccessFile raf = new RandomAccessFile(iso, "r");
             FileChannel ch = raf.getChannel()) {
            try {
                XdvdfsExtractor.inspect(ch, null);
                throw new AssertionError("Expected InvalidIsoException for path traversal");
            } catch (XdvdfsExtractor.InvalidIsoException expected) {
                assertTrue(expected.getMessage().contains("Unsafe"), "unsafe name message");
            }
        }
    }

    private static void testCancellation(File tmpRoot) throws Exception {
        File iso = new File(tmpRoot, "cancel.iso");
        buildSyntheticIso(iso, 0L, "XEX".getBytes(StandardCharsets.UTF_8),
                "MAP".getBytes(StandardCharsets.UTF_8), "a.xxx");
        File outDir = new File(tmpRoot, "out-cancel");
        try (RandomAccessFile raf = new RandomAccessFile(iso, "r");
             FileChannel ch = raf.getChannel()) {
            XdvdfsExtractor.ExtractionPlan plan = XdvdfsExtractor.inspect(ch, null);
            AtomicBoolean cancelled = new AtomicBoolean(true);
            try {
                XdvdfsExtractor.extract(ch, plan, outDir, cancelled, null);
                throw new AssertionError("Expected CancelledException");
            } catch (XdvdfsExtractor.CancelledException expected) {
                // ok
            }
        }
    }

    private static void testIsGameInstalledEdgeCases(File tmpRoot) throws Exception {
        assertTrue(!XdvdfsExtractor.isGameInstalled(null), "null dir");
        assertTrue(!XdvdfsExtractor.isGameInstalled(new File(tmpRoot, "missing")), "missing dir");

        File empty = new File(tmpRoot, "inst-empty");
        empty.mkdirs();
        assertTrue(!XdvdfsExtractor.isGameInstalled(empty), "empty dir");

        File zeroXex = new File(tmpRoot, "inst-zero");
        new File(zeroXex, "WillowGame").mkdirs();
        new File(zeroXex, "default.xex").createNewFile();
        assertTrue(!XdvdfsExtractor.isGameInstalled(zeroXex), "0-byte default.xex");

        File noWillow = new File(tmpRoot, "inst-nowillow");
        noWillow.mkdirs();
        Files.write(new File(noWillow, "default.xex").toPath(), new byte[]{1, 2, 3});
        assertTrue(!XdvdfsExtractor.isGameInstalled(noWillow), "missing WillowGame");

        File valid = new File(tmpRoot, "inst-valid");
        new File(valid, "WillowGame").mkdirs();
        Files.write(new File(valid, "default.xex").toPath(), new byte[]{1, 2, 3});
        assertTrue(XdvdfsExtractor.isGameInstalled(valid), "valid install");
    }

    private static void testCheckFreeSpace() throws Exception {
        XdvdfsExtractor.checkFreeSpace(10_000_000_000L, 6_000_000_000L, 256_000_000L);
        try {
            XdvdfsExtractor.checkFreeSpace(1_000_000_000L, 6_000_000_000L, 256_000_000L);
            throw new AssertionError("Expected IOException for insufficient free space");
        } catch (java.io.IOException expected) {
            assertTrue(expected.getMessage().contains("Not enough free storage"), "free space msg");
        }
    }

    private static void testFinalizeInstallFresh(File tmpRoot) throws Exception {
        File base = new File(tmpRoot, "fin-fresh");
        File staging = new File(base, "game.tmp");
        File game = new File(base, "game");
        new File(staging, "WillowGame").mkdirs();
        Files.write(new File(staging, "default.xex").toPath(), new byte[]{1, 2, 3});

        XdvdfsExtractor.finalizeInstall(base, staging, game, "ABCDEF");
        assertTrue(!staging.exists(), "staging removed");
        assertTrue(XdvdfsExtractor.isGameInstalled(game), "game installed");
        String marker = Files.readString(new File(game, XdvdfsExtractor.READY_MARKER).toPath()).trim();
        assertEq("ABCDEF", marker, "ready marker");
    }

    private static void testFinalizeInstallReplacesReadOnly(File tmpRoot) throws Exception {
        File base = new File(tmpRoot, "fin-ro");
        File game = new File(base, "game");
        File lockedSub = new File(game, "WillowGame");
        lockedSub.mkdirs();
        File lockedFile = new File(lockedSub, "old.xxx");
        Files.write(lockedFile.toPath(), new byte[]{9});
        lockedSub.setWritable(false);

        File staging = new File(base, "game.tmp");
        new File(staging, "WillowGame").mkdirs();
        Files.write(new File(staging, "default.xex").toPath(), new byte[]{4, 5, 6});

        try {
            XdvdfsExtractor.finalizeInstall(base, staging, game, "NEWSHA");
            assertTrue(XdvdfsExtractor.isGameInstalled(game), "replaced install valid");
            String marker = Files.readString(new File(game, XdvdfsExtractor.READY_MARKER).toPath()).trim();
            assertEq("NEWSHA", marker, "replaced ready marker");
        } finally {
            // Restore write permission on any renamed stale dir so tmpRoot cleanup succeeds.
            File[] siblings = base.listFiles();
            if (siblings != null) {
                for (File s : siblings) {
                    File sub = new File(s, "WillowGame");
                    if (sub.exists()) {
                        sub.setWritable(true);
                    }
                }
            }
        }
    }

    private static void testConfigStoreRoundTripAndPresets(File tmpRoot) throws Exception {
        File home = new File(tmpRoot, "cfg-home");
        home.mkdirs();
        File toml = new File(home, ConfigStore.FILE_NAME);
        Files.writeString(toml.toPath(),
                "# Custom user comment\n"
                + "custom_cvar = 42\n"
                + "readback_resolve = \"full\"\n"
                + "gpu_sin_msaa = false\n",
                StandardCharsets.UTF_8);

        ConfigStore loaded = ConfigStore.load(home);
        assertEq("full", loaded.readbackResolve, "parsed readback_resolve");
        assertEq(false, loaded.noMsaa, "parsed gpu_sin_msaa");

        loaded.applyPreset("performance");
        assertEq("fast", loaded.readbackResolve, "perf preset readback");
        assertEq(false, loaded.asyncShaders, "perf preset asyncShaders");
        assertEq(-1, loaded.pipelineThreads, "perf preset pipelineThreads");
        assertEq(false, loaded.threadPlacement, "perf preset threadPlacement");

        loaded.save(home);
        String saved = Files.readString(toml.toPath(), StandardCharsets.UTF_8);
        assertTrue(saved.contains("# Custom user comment"), "comment preserved");
        assertTrue(saved.contains("custom_cvar = 42"), "custom key preserved");
        assertTrue(saved.contains("readback_resolve = \"fast\""), "updated readback saved");

        ConfigStore reloaded = ConfigStore.load(home);
        assertEq("fast", reloaded.readbackResolve, "reloaded readback");
        assertEq(false, reloaded.asyncShaders, "reloaded asyncShaders");
        assertEq(-1, reloaded.pipelineThreads, "reloaded pipelineThreads");
    }

    /**
     * Builds a minimal valid XDVDFS image with:
     *   sector 32: volume header
     *   sector 33: root directory (default.xex + WillowGame dir)
     *   sector 34: WillowGame directory (childName)
     *   sector 35: default.xex data
     *   sector 36: childName data
     */
    private static void buildSyntheticIso(File iso, long partOffset,
                                          byte[] xexData, byte[] mapData,
                                          String childName) throws Exception {
        try (RandomAccessFile raf = new RandomAccessFile(iso, "rw")) {
            raf.setLength(partOffset + 38L * SECTOR);

            // Sector 32: header
            ByteBuffer hdr = ByteBuffer.allocate(SECTOR).order(ByteOrder.LITTLE_ENDIAN);
            hdr.position(0);
            hdr.put(MAGIC);
            hdr.putInt(0x14, 33); // root sector
            hdr.putInt(0x18, SECTOR); // root size
            hdr.position(0x7EC);
            hdr.put(MAGIC);
            raf.seek(partOffset + 32L * SECTOR);
            raf.write(hdr.array());

            // Sector 33: root dir (node 0: default.xex, right child at offset 32: WillowGame)
            ByteBuffer rootDir = ByteBuffer.allocate(SECTOR).order(ByteOrder.LITTLE_ENDIAN);
            writeDirEntry(rootDir, 0, 0, 32 / 4, 35, xexData.length, 0x00, "default.xex");
            writeDirEntry(rootDir, 32, 0, 0, 34, SECTOR, 0x10, "WillowGame");
            raf.seek(partOffset + 33L * SECTOR);
            raf.write(rootDir.array());

            // Sector 34: WillowGame dir
            ByteBuffer subDir = ByteBuffer.allocate(SECTOR).order(ByteOrder.LITTLE_ENDIAN);
            writeDirEntry(subDir, 0, 0, 0, 36, mapData.length, 0x00, childName);
            raf.seek(partOffset + 34L * SECTOR);
            raf.write(subDir.array());

            // Sector 35: default.xex
            raf.seek(partOffset + 35L * SECTOR);
            raf.write(xexData);

            // Sector 36: map file
            raf.seek(partOffset + 36L * SECTOR);
            raf.write(mapData);
        }
    }

    private static void writeDirEntry(ByteBuffer buf, int offset, int left, int right,
                                      int sector, int size, int attr, String name) {
        byte[] nb = name.getBytes(StandardCharsets.ISO_8859_1);
        buf.putShort(offset, (short) left);
        buf.putShort(offset + 2, (short) right);
        buf.putInt(offset + 4, sector);
        buf.putInt(offset + 8, size);
        buf.put(offset + 12, (byte) attr);
        buf.put(offset + 13, (byte) nb.length);
        buf.position(offset + 14);
        buf.put(nb);
    }

    private static String sha256Hex(byte[] data) throws Exception {
        byte[] d = MessageDigest.getInstance("SHA-256").digest(data);
        StringBuilder sb = new StringBuilder();
        for (byte b : d) {
            sb.append(String.format(Locale.US, "%02X", b & 0xFF));
        }
        return sb.toString();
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
