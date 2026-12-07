package com.borderlands.recomp;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/**
 * Pure-Java manager for exporting and importing Borderlands 2 save data
 * (ReXGlue user_data_root under files/home/borderlands/, excluding caches).
 */
public final class SaveDataManager {
    private static final String APP_DIR_NAME = "borderlands";
    private static final String[] EXCLUDED_TOP_DIRS = {"cache", "cache_partition", "logs"};

    private SaveDataManager() {
    }

    public static File saveRoot(File homeDir) {
        return new File(homeDir, APP_DIR_NAME);
    }

    public static String defaultBackupFilename() {
        String ts = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date());
        return "borderlands2-saves-" + ts + ".zip";
    }

    public static boolean hasSaveData(File homeDir) {
        File root = saveRoot(homeDir);
        return countSaveFiles(root, root) > 0;
    }

    /**
     * Exports all save/profile files under homeDir/borderlands/ (excluding cache
     * directories) to a zip stream. Returns the number of files written.
     */
    public static int exportToZip(File homeDir, OutputStream out) throws IOException {
        File root = saveRoot(homeDir);
        if (!root.isDirectory()) {
            throw new IOException("No save data found.");
        }
        int[] count = {0};
        byte[] buf = new byte[64 * 1024];
        try (ZipOutputStream zos = new ZipOutputStream(out)) {
            zipRecursive(root, root, zos, buf, count);
        }
        if (count[0] == 0) {
            throw new IOException("No save data found.");
        }
        return count[0];
    }

    /**
     * Imports save/profile files from a zip stream into homeDir/borderlands/.
     * Rejects zip-slip entries and skips excluded cache directories.
     * Returns the number of files extracted.
     */
    public static int importFromZip(InputStream in, File homeDir) throws IOException {
        File root = saveRoot(homeDir);
        if (!root.exists() && !root.mkdirs()) {
            throw new IOException("Could not create save directory: " + root);
        }
        String canonicalRoot = root.getCanonicalPath();
        if (!canonicalRoot.endsWith(File.separator)) {
            canonicalRoot = canonicalRoot + File.separator;
        }

        int count = 0;
        byte[] buf = new byte[64 * 1024];
        try (ZipInputStream zis = new ZipInputStream(in)) {
            ZipEntry entry;
            while ((entry = zis.getNextEntry()) != null) {
                if (entry.isDirectory()) {
                    zis.closeEntry();
                    continue;
                }
                String rel = normalizeRelativePath(entry.getName());
                if (rel == null || isExcludedPath(rel)) {
                    zis.closeEntry();
                    continue;
                }

                File dest = new File(root, rel);
                String canonicalDest = dest.getCanonicalPath();
                if (!canonicalDest.startsWith(canonicalRoot)) {
                    throw new IOException("Unsafe zip entry: " + entry.getName());
                }

                File parent = dest.getParentFile();
                if (parent != null && !parent.exists() && !parent.mkdirs()) {
                    throw new IOException("Could not create directory: " + parent);
                }

                File tmp = new File(parent, dest.getName() + ".tmp");
                try (FileOutputStream fos = new FileOutputStream(tmp)) {
                    int n;
                    while ((n = zis.read(buf)) > 0) {
                        fos.write(buf, 0, n);
                    }
                }
                if (dest.exists() && !dest.delete()) {
                    tmp.delete();
                    throw new IOException("Could not replace " + rel);
                }
                if (!tmp.renameTo(dest)) {
                    tmp.delete();
                    throw new IOException("Could not move " + rel + " into place");
                }
                count++;
                zis.closeEntry();
            }
        }
        if (count == 0) {
            throw new IOException("No save files found in the selected .zip.");
        }
        return count;
    }

    private static int countSaveFiles(File root, File dir) {
        if (!dir.isDirectory()) {
            return 0;
        }
        File[] children = dir.listFiles();
        if (children == null) {
            return 0;
        }
        int total = 0;
        for (File child : children) {
            if (dir.equals(root) && isExcludedTopDir(child.getName())) {
                continue;
            }
            if (child.isDirectory()) {
                total += countSaveFiles(root, child);
            } else if (child.isFile()) {
                total++;
            }
        }
        return total;
    }

    private static void zipRecursive(File root, File dir, ZipOutputStream zos,
                                     byte[] buf, int[] count) throws IOException {
        File[] children = dir.listFiles();
        if (children == null) {
            return;
        }
        String rootPath = root.getAbsolutePath();
        for (File child : children) {
            if (dir.equals(root) && isExcludedTopDir(child.getName())) {
                continue;
            }
            if (child.isDirectory()) {
                zipRecursive(root, child, zos, buf, count);
            } else if (child.isFile()) {
                String rel = child.getAbsolutePath().substring(rootPath.length() + 1)
                        .replace(File.separatorChar, '/');
                zos.putNextEntry(new ZipEntry(rel));
                try (FileInputStream fis = new FileInputStream(child)) {
                    int n;
                    while ((n = fis.read(buf)) > 0) {
                        zos.write(buf, 0, n);
                    }
                }
                zos.closeEntry();
                count[0]++;
            }
        }
    }

    private static boolean isExcludedTopDir(String name) {
        for (String excluded : EXCLUDED_TOP_DIRS) {
            if (excluded.equalsIgnoreCase(name)) {
                return true;
            }
        }
        return false;
    }

    private static boolean isExcludedPath(String rel) {
        int slash = rel.indexOf('/');
        String top = slash >= 0 ? rel.substring(0, slash) : rel;
        return isExcludedTopDir(top);
    }

    private static String normalizeRelativePath(String raw) {
        if (raw == null) {
            return null;
        }
        String p = raw.replace('\\', '/');
        while (p.startsWith("/")) {
            p = p.substring(1);
        }
        if (p.isEmpty() || p.endsWith("/")) {
            return null;
        }
        return p;
    }
}
