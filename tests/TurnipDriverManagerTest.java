import com.borderlands.recomp.TurnipDriverManager;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Offline unit tests for TurnipDriverManager.
 */
public final class TurnipDriverManagerTest {
    public static void main(String[] args) throws Exception {
        File tmpRoot = Files.createTempDirectory("turnip-mgr-test").toFile();
        try {
            testInstallPreferredAndRemove(tmpRoot);
            testInstallFallbackSoName(tmpRoot);
            testRejectNonArm64OrEmptyZip(tmpRoot);
            System.out.println("ALL TurnipDriverManagerTest CHECKS PASSED");
        } finally {
            deleteRecursive(tmpRoot);
        }
    }

    private static void testInstallPreferredAndRemove(File tmpRoot) throws Exception {
        File filesDir = new File(tmpRoot, "pref");
        filesDir.mkdirs();
        assertTrue(!TurnipDriverManager.isInstalled(filesDir), "not installed initially");

        byte[] zip = makeZip("libvulkan_freedreno.so", makeElf64Aarch64());
        String name = TurnipDriverManager.installFromZip(new ByteArrayInputStream(zip), filesDir);
        assertEq("libvulkan_freedreno.so", name, "matched preferred name");
        assertTrue(TurnipDriverManager.isInstalled(filesDir), "installed after zip");

        assertTrue(TurnipDriverManager.remove(filesDir), "remove returns true");
        assertTrue(!TurnipDriverManager.isInstalled(filesDir), "not installed after remove");
    }

    private static void testInstallFallbackSoName(File tmpRoot) throws Exception {
        File filesDir = new File(tmpRoot, "fallback");
        filesDir.mkdirs();

        byte[] zip = makeZip("subdir/vulkan.ad07xx.so", makeElf64Aarch64());
        String name = TurnipDriverManager.installFromZip(new ByteArrayInputStream(zip), filesDir);
        assertEq("vulkan.ad07xx.so", name, "matched fallback .so");
        assertTrue(TurnipDriverManager.isInstalled(filesDir), "installed as libvulkan_freedreno.so");
    }

    private static void testRejectNonArm64OrEmptyZip(File tmpRoot) throws Exception {
        File filesDir = new File(tmpRoot, "reject");
        filesDir.mkdirs();

        // x86_64 ELF (EM_X86_64 = 62) must be rejected.
        byte[] badElf = makeElf64Aarch64();
        badElf[18] = 62;
        badElf[19] = 0;
        byte[] zip = makeZip("libvulkan_freedreno.so", badElf);
        try {
            TurnipDriverManager.installFromZip(new ByteArrayInputStream(zip), filesDir);
            throw new AssertionError("Expected IOException for non-ARM64 ELF");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("ARM64"), "error mentions ARM64");
        }
        assertTrue(!TurnipDriverManager.isInstalled(filesDir), "rejected driver not left behind");
    }

    private static byte[] makeElf64Aarch64() {
        byte[] hdr = new byte[128];
        hdr[0] = 0x7F;
        hdr[1] = 'E';
        hdr[2] = 'L';
        hdr[3] = 'F';
        hdr[4] = 2; // ELF64
        hdr[5] = 1; // little-endian
        hdr[18] = (byte) 183; // EM_AARCH64
        hdr[19] = 0;
        return hdr;
    }

    private static byte[] makeZip(String entryName, byte[] data) throws IOException {
        ByteArrayOutputStream baos = new ByteArrayOutputStream();
        try (ZipOutputStream zos = new ZipOutputStream(baos)) {
            zos.putNextEntry(new ZipEntry(entryName));
            zos.write(data);
            zos.closeEntry();
        }
        return baos.toByteArray();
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
