package com.borderlands.recomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Pure-Java Xbox 360 XDVDFS (.iso) inspector and streaming extractor.
 *
 * Probes standard Xbox 360 game partition offsets (XISO, XGD2, XGD3),
 * verifies default.xex against the expected SHA-256 before extracting,
 * and streams all game files to disk using a seekable FileChannel.
 */
public final class XdvdfsExtractor {
    public static final String EXPECTED_XEX_SHA256 =
            "0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16";
    public static final String EXPECTED_TITLE_ID = "0x5454087C";
    public static final String READY_MARKER = ".ready";

    private static final int SECTOR_SIZE = 2048;
    private static final long HEADER_SECTOR = 32L;
    private static final byte[] MAGIC =
            "MICROSOFT*XBOX*MEDIA".getBytes(StandardCharsets.US_ASCII);
    private static final int MAGIC_FOOTER_OFFSET = 0x7EC;
    private static final int ATTR_DIRECTORY = 0x10;
    private static final int COPY_BUFFER_SIZE = 2 * 1024 * 1024; // 2 MiB

    // Known Xbox 360 XDVDFS partition base offsets.
    private static final long[] PARTITION_OFFSETS = {
            0x00000000L, // XISO / trimmed image
            0x0FD90000L, // XGD2 (standard Xbox 360 disc)
            0x02080000L, // XGD3
            0x18300000L  // XGD1 (original Xbox fallback)
    };

    public static final class Entry {
        public final String relativePath;
        public final long sector;
        public final long size;

        Entry(String relativePath, long sector, long size) {
            this.relativePath = relativePath;
            this.sector = sector;
            this.size = size;
        }
    }

    public static final class ExtractionPlan {
        public final long partitionOffset;
        public final List<Entry> files;
        public final long totalBytes;
        public final String xexSha256;

        ExtractionPlan(long partitionOffset, List<Entry> files, long totalBytes, String xexSha256) {
            this.partitionOffset = partitionOffset;
            this.files = files;
            this.totalBytes = totalBytes;
            this.xexSha256 = xexSha256;
        }
    }

    public interface ProgressListener {
        void onProgress(long bytesDone, long totalBytes, int filesDone, int totalFiles, String currentFile);
    }

    public static final class CancelledException extends IOException {
        public CancelledException() {
            super("Extraction cancelled");
        }
    }

    public static final class InvalidIsoException extends IOException {
        public InvalidIsoException(String message) {
            super(message);
        }
    }

    private XdvdfsExtractor() {
    }

    /**
     * Returns true if gameDir already contains a usable Borderlands 2 install
     * (either extracted on-device or pushed via android/push_game.sh).
     */
    public static boolean isGameInstalled(File gameDir) {
        if (gameDir == null || !gameDir.isDirectory()) {
            return false;
        }
        File xex = new File(gameDir, "default.xex");
        File willow = new File(gameDir, "WillowGame");
        return xex.isFile() && xex.length() > 0 && willow.isDirectory();
    }

    /**
     * Verifies that availableBytes covers requiredBytes + headroomBytes.
     */
    public static void checkFreeSpace(long availableBytes, long requiredBytes, long headroomBytes)
            throws IOException {
        long neededBytes = requiredBytes + headroomBytes;
        if (availableBytes < neededBytes) {
            throw new IOException(String.format(Locale.US,
                    "Not enough free storage. Need %.2f GB, available %.2f GB.",
                    neededBytes / (1024.0 * 1024.0 * 1024.0),
                    availableBytes / (1024.0 * 1024.0 * 1024.0)));
        }
    }

    /**
     * Writes the .ready marker into stagingDir and promotes stagingDir -> gameDir.
     * If an existing gameDir cannot be fully deleted (e.g. shell-owned files from
     * adb push), renames it aside before promoting stagingDir.
     */
    public static void finalizeInstall(File baseDir, File stagingDir, File gameDir, String xexSha256)
            throws IOException {
        File marker = new File(stagingDir, READY_MARKER);
        try (FileOutputStream out = new FileOutputStream(marker)) {
            out.write((xexSha256 + "\n").getBytes(StandardCharsets.UTF_8));
        }

        if (gameDir.exists()) {
            deleteRecursive(gameDir);
            if (gameDir.exists()) {
                File stale = new File(baseDir, "game.old." + System.currentTimeMillis());
                gameDir.renameTo(stale);
                deleteRecursive(stale);
            }
        }
        if (!stagingDir.renameTo(gameDir)) {
            throw new IOException("Could not finalize extracted game folder.");
        }
    }

    public static void deleteRecursive(File f) {
        if (f == null || !f.exists()) {
            return;
        }
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File child : children) {
                    deleteRecursive(child);
                }
            }
        }
        f.delete();
    }

    /**
     * Probes the ISO for an XDVDFS partition, walks the directory tree, and
     * verifies default.xex against expectedSha256 (pass null to skip hash check).
     */
    public static ExtractionPlan inspect(FileChannel channel, String expectedSha256) throws IOException {
        long fileSize = channel.size();
        long partitionOffset = -1;
        long rootSector = 0;
        long rootSize = 0;

        ByteBuffer header = ByteBuffer.allocate(SECTOR_SIZE).order(ByteOrder.LITTLE_ENDIAN);
        for (long base : PARTITION_OFFSETS) {
            long headerPos = base + HEADER_SECTOR * SECTOR_SIZE;
            if (headerPos + SECTOR_SIZE > fileSize) {
                continue;
            }
            header.clear();
            readFully(channel, header, headerPos);
            header.flip();
            if (matchesMagic(header, 0) && matchesMagic(header, MAGIC_FOOTER_OFFSET)) {
                partitionOffset = base;
                rootSector = Integer.toUnsignedLong(header.getInt(0x14));
                rootSize = Integer.toUnsignedLong(header.getInt(0x18));
                break;
            }
        }

        if (partitionOffset < 0) {
            throw new InvalidIsoException(
                    "Not a recognized Xbox 360 ISO (XDVDFS header not found).");
        }
        if (rootSize == 0 || rootSize > 64L * 1024 * 1024) {
            throw new InvalidIsoException("Invalid XDVDFS root directory size: " + rootSize);
        }

        List<Entry> files = new ArrayList<>();
        walkDirectory(channel, partitionOffset, fileSize, "", rootSector, rootSize, files);

        Entry defaultXex = null;
        long totalBytes = 0;
        for (Entry e : files) {
            totalBytes += e.size;
            if (e.relativePath.equalsIgnoreCase("default.xex")) {
                defaultXex = e;
            }
        }

        if (defaultXex == null) {
            throw new InvalidIsoException("ISO does not contain default.xex at the disc root.");
        }

        String actualSha256 = sha256OfEntry(channel, partitionOffset, defaultXex);
        if (expectedSha256 != null && !expectedSha256.equalsIgnoreCase(actualSha256)) {
            throw new InvalidIsoException(
                    "Unsupported Borderlands 2 disc/version.\n"
                    + "Expected default.xex SHA-256: " + expectedSha256.substring(0, 12) + "...\n"
                    + "Found: " + actualSha256.substring(0, 12) + "...");
        }

        return new ExtractionPlan(partitionOffset, files, totalBytes, actualSha256);
    }

    /**
     * Streams all files in plan into destDir.
     */
    public static void extract(FileChannel channel,
                               ExtractionPlan plan,
                               File destDir,
                               AtomicBoolean cancelled,
                               ProgressListener listener) throws IOException {
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("Could not create destination directory: " + destDir);
        }

        ByteBuffer buf = ByteBuffer.allocate(COPY_BUFFER_SIZE);
        byte[] array = buf.array();
        long bytesDone = 0;
        int filesDone = 0;
        int totalFiles = plan.files.size();

        for (Entry entry : plan.files) {
            if (cancelled != null && cancelled.get()) {
                throw new CancelledException();
            }

            File outFile = new File(destDir, entry.relativePath);
            File parent = outFile.getParentFile();
            if (parent != null && !parent.exists() && !parent.mkdirs()) {
                throw new IOException("Could not create directory: " + parent);
            }

            long srcPos = plan.partitionOffset + entry.sector * SECTOR_SIZE;
            long remaining = entry.size;

            try (FileOutputStream out = new FileOutputStream(outFile)) {
                while (remaining > 0) {
                    if (cancelled != null && cancelled.get()) {
                        throw new CancelledException();
                    }
                    int chunk = (int) Math.min(remaining, COPY_BUFFER_SIZE);
                    buf.clear();
                    buf.limit(chunk);
                    readFully(channel, buf, srcPos);
                    out.write(array, 0, chunk);
                    srcPos += chunk;
                    remaining -= chunk;
                    bytesDone += chunk;
                    if (listener != null) {
                        listener.onProgress(bytesDone, plan.totalBytes, filesDone, totalFiles,
                                entry.relativePath);
                    }
                }
            }

            filesDone++;
            if (listener != null) {
                listener.onProgress(bytesDone, plan.totalBytes, filesDone, totalFiles,
                        entry.relativePath);
            }
        }
    }

    private static void walkDirectory(FileChannel channel,
                                      long partitionOffset,
                                      long fileSize,
                                      String prefix,
                                      long dirSector,
                                      long dirSize,
                                      List<Entry> outFiles) throws IOException {
        if (dirSize == 0) {
            return;
        }
        if (dirSize > 64L * 1024 * 1024) {
            throw new InvalidIsoException("Directory table too large: " + dirSize);
        }
        long dirOffset = partitionOffset + dirSector * SECTOR_SIZE;
        if (dirOffset < 0 || dirOffset + dirSize > fileSize) {
            throw new InvalidIsoException("Directory extends past end of ISO: " + prefix);
        }

        ByteBuffer table = ByteBuffer.allocate((int) dirSize).order(ByteOrder.LITTLE_ENDIAN);
        readFully(channel, table, dirOffset);
        table.flip();

        Deque<Integer> stack = new ArrayDeque<>();
        Set<Integer> visited = new HashSet<>();
        stack.push(0);

        while (!stack.isEmpty()) {
            int pos = stack.pop();
            if (pos < 0 || pos + 14 > dirSize || !visited.add(pos)) {
                continue;
            }

            int left = Short.toUnsignedInt(table.getShort(pos));
            int right = Short.toUnsignedInt(table.getShort(pos + 2));
            long sector = Integer.toUnsignedLong(table.getInt(pos + 4));
            long size = Integer.toUnsignedLong(table.getInt(pos + 8));
            int attr = table.get(pos + 12) & 0xFF;
            int nameLen = table.get(pos + 13) & 0xFF;

            if (pos + 14 + nameLen > dirSize) {
                throw new InvalidIsoException("Corrupt directory entry at offset " + pos);
            }

            if (right != 0 && right != 0xFFFF) {
                stack.push(right * 4);
            }
            if (left != 0 && left != 0xFFFF) {
                stack.push(left * 4);
            }

            if (nameLen == 0) {
                continue;
            }
            byte[] nameBytes = new byte[nameLen];
            table.position(pos + 14);
            table.get(nameBytes);
            String name = new String(nameBytes, StandardCharsets.ISO_8859_1);
            validateName(name);

            String relPath = prefix.isEmpty() ? name : (prefix + "/" + name);
            if ((attr & ATTR_DIRECTORY) != 0) {
                walkDirectory(channel, partitionOffset, fileSize, relPath, sector, size, outFiles);
            } else {
                long dataEnd = partitionOffset + sector * SECTOR_SIZE + size;
                if (dataEnd > fileSize) {
                    throw new InvalidIsoException("File extends past end of ISO: " + relPath);
                }
                outFiles.add(new Entry(relPath, sector, size));
            }
        }
    }

    private static void validateName(String name) throws InvalidIsoException {
        if (name.equals(".") || name.equals("..")
                || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0
                || name.indexOf('\0') >= 0) {
            throw new InvalidIsoException("Unsafe entry name in ISO: " + name);
        }
    }

    private static String sha256OfEntry(FileChannel channel, long partitionOffset, Entry entry)
            throws IOException {
        MessageDigest md;
        try {
            md = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("SHA-256 unavailable", e);
        }
        ByteBuffer buf = ByteBuffer.allocate(256 * 1024);
        long pos = partitionOffset + entry.sector * SECTOR_SIZE;
        long remaining = entry.size;
        while (remaining > 0) {
            int chunk = (int) Math.min(remaining, buf.capacity());
            buf.clear();
            buf.limit(chunk);
            readFully(channel, buf, pos);
            md.update(buf.array(), 0, chunk);
            pos += chunk;
            remaining -= chunk;
        }
        byte[] digest = md.digest();
        StringBuilder sb = new StringBuilder(digest.length * 2);
        for (byte b : digest) {
            sb.append(String.format(Locale.US, "%02X", b & 0xFF));
        }
        return sb.toString();
    }

    private static boolean matchesMagic(ByteBuffer buf, int offset) {
        for (int i = 0; i < MAGIC.length; i++) {
            if (buf.get(offset + i) != MAGIC[i]) {
                return false;
            }
        }
        return true;
    }

    private static void readFully(FileChannel channel, ByteBuffer dst, long position)
            throws IOException {
        long pos = position;
        while (dst.hasRemaining()) {
            int n = channel.read(dst, pos);
            if (n < 0) {
                throw new InvalidIsoException("Unexpected end of ISO at byte offset " + pos);
            }
            pos += n;
        }
    }
}
