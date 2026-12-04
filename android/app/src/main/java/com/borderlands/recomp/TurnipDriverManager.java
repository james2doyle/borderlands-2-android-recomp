package com.borderlands.recomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Pure-Java manager for installing, validating, and removing a custom
 * ARM64 Vulkan driver (e.g. Mesa Turnip .zip) in app-private storage.
 */
public final class TurnipDriverManager {
    public static final String TURNIP_REL_DIR = "drivers/turnip";
    public static final String TURNIP_LIB = "libvulkan_freedreno.so";

    private TurnipDriverManager() {
    }

    public static File driverFile(File privateFilesDir) {
        return new File(new File(privateFilesDir, TURNIP_REL_DIR), TURNIP_LIB);
    }

    public static boolean isInstalled(File privateFilesDir) {
        File lib = driverFile(privateFilesDir);
        return lib.isFile() && isUsableVulkanDriver(lib);
    }

    public static boolean remove(File privateFilesDir) {
        File lib = driverFile(privateFilesDir);
        return !lib.exists() || lib.delete();
    }

    /**
     * Extracts a valid ARM64 Vulkan .so from a user-selected .zip stream into
     * privateFilesDir/drivers/turnip/libvulkan_freedreno.so.
     *
     * Prefers an entry named libvulkan_freedreno.so, falling back to the first
     * valid ELF64/AArch64 .so entry in the archive.
     */
    public static String installFromZip(InputStream zipStream, File privateFilesDir)
            throws IOException {
        File dir = new File(privateFilesDir, TURNIP_REL_DIR);
        if (!dir.exists() && !dir.mkdirs()) {
            throw new IOException("Could not create driver directory: " + dir);
        }

        File target = new File(dir, TURNIP_LIB);
        File tmp = new File(dir, TURNIP_LIB + ".tmp");
        String matchedName = null;

        try (ZipInputStream zis = new ZipInputStream(zipStream)) {
            ZipEntry entry;
            byte[] buf = new byte[128 * 1024];
            while ((entry = zis.getNextEntry()) != null) {
                if (entry.isDirectory()) {
                    continue;
                }
                String name = entry.getName();
                String base = name.substring(name.lastIndexOf('/') + 1);
                boolean isPreferred = base.equals(TURNIP_LIB);
                boolean isSo = base.toLowerCase(Locale.US).endsWith(".so");
                if (!isPreferred && (!isSo || matchedName != null)) {
                    continue;
                }

                try (FileOutputStream out = new FileOutputStream(tmp)) {
                    int n;
                    while ((n = zis.read(buf)) > 0) {
                        out.write(buf, 0, n);
                    }
                }
                if (isUsableVulkanDriver(tmp)) {
                    matchedName = base;
                    if (isPreferred) {
                        break;
                    }
                } else {
                    tmp.delete();
                }
            }
        } catch (IOException e) {
            tmp.delete();
            throw e;
        }

        if (matchedName == null || !tmp.isFile()) {
            tmp.delete();
            throw new IOException("No valid ARM64 Vulkan driver (.so) found in the selected .zip.");
        }

        if (target.exists() && !target.delete()) {
            tmp.delete();
            throw new IOException("Could not replace existing Turnip driver.");
        }
        if (!tmp.renameTo(target)) {
            tmp.delete();
            throw new IOException("Could not finalize Turnip driver installation.");
        }
        return matchedName;
    }

    /** Validates ELF64, little-endian, EM_AARCH64 (183). */
    public static boolean isUsableVulkanDriver(File so) {
        if (so == null || !so.isFile()) {
            return false;
        }
        try (RandomAccessFile raf = new RandomAccessFile(so, "r")) {
            if (raf.length() < 64) {
                return false;
            }
            byte[] hdr = new byte[64];
            raf.readFully(hdr);
            if (!(hdr[0] == 0x7F && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F')) {
                return false;
            }
            if (hdr[4] != 2 || hdr[5] != 1) {
                return false; // ELF64, little-endian
            }
            int machine = (hdr[18] & 0xFF) | ((hdr[19] & 0xFF) << 8);
            return machine == 183; // EM_AARCH64
        } catch (Exception e) {
            return false;
        }
    }
}
