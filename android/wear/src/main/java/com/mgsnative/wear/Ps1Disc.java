package com.mgsnative.wear;

import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * PS1 disc helpers for the ROM inbox: turns whatever the player sent (.bin, .bin + .cue, .chd,
 * a raw-sector .iso/.img) into raw 2352-byte images and tells the discs apart by their boot EXE.
 * Plain 2048-byte .iso files are refused: they lose the XA audio/video sectors the game streams.
 * Shared by the PS1 ports; keep the copies identical except for the package.
 */
final class Ps1Disc {

    private Ps1Disc() {}

    private static final String TAG = "Ps1Disc";
    static final int SECTOR = 2352;

    /** File types the inbox lets through (the rest is refused before upload). */
    static boolean isDiscFile(String name) {
        String n = name == null ? "" : name.toLowerCase(Locale.ROOT);
        return n.endsWith(".bin") || n.endsWith(".cue") || n.endsWith(".chd") || n.endsWith(".iso") || n.endsWith(".img");
    }

    static String refuseKey(String name) {
        String n = name == null ? "" : name.toLowerCase(Locale.ROOT);
        if (n.endsWith(".zip") || n.endsWith(".7z") || n.endsWith(".rar")) return "notRom";
        if (n.endsWith(".pbp") || n.endsWith(".ecm")) return "notRom";
        return "notRom";
    }

    /**
     * Raw images out of one upload batch, in upload order. .cue files only pick which .bin to use;
     * .chd files are converted (needs the chdconv native library). Throws a text key on refusal.
     */
    static List<File> rawImages(List<File> staged, RomInbox.Progress progress) throws RomInbox.Refused {
        List<File> bins = new ArrayList<>();
        List<File> cues = new ArrayList<>();
        List<File> chds = new ArrayList<>();
        for (File f : staged) {
            String n = f.getName().toLowerCase(Locale.ROOT);
            if (n.endsWith(".cue")) cues.add(f);
            else if (n.endsWith(".chd")) chds.add(f);
            else bins.add(f);
        }
        List<File> out = new ArrayList<>();
        // Each .cue points to its data track (FILE "x.bin" BINARY): use those, in cue order.
        for (File cue : cues) {
            File data = firstTrack(cue, bins);
            if (data != null && !out.contains(data)) out.add(data);
        }
        // Loose .bin/.iso/.img without a .cue: one disc each (multi-track dumps put the data track first).
        for (File b : bins) {
            if (out.contains(b) || belongsToSomeCue(b, cues)) continue;
            out.add(b);
        }
        int i = 0;
        for (File chd : chds) {
            final int base = i * 100 / Math.max(1, chds.size());
            final int span = 100 / Math.max(1, chds.size());
            File bin = new File(chd.getParentFile(), chd.getName().replaceAll("(?i)\\.chd$", "") + ".bin");
            Chd.toBin(chd, bin, p -> { if (progress != null) progress.update(base + p * span / 100); });
            chd.delete();
            out.add(bin);
            i++;
        }
        if (out.isEmpty()) throw new RomInbox.Refused(cues.isEmpty() ? "notRom" : "cueAlone");
        for (File f : out) {
            String why = checkRaw(f);
            if (why != null) throw new RomInbox.Refused(why);
        }
        return out;
    }

    /** null if f is a raw Mode 2 PS1 image, else a text key. */
    static String checkRaw(File f) {
        long len = f.length();
        if (len < 16L * SECTOR + 64) return "notRom";
        try (RandomAccessFile raf = new RandomAccessFile(f, "r")) {
            byte[] sync = new byte[12];
            raf.readFully(sync);
            boolean raw = sync[0] == 0 && sync[11] == 0;
            for (int i = 1; i <= 10 && raw; i++) raw = (sync[i] & 0xFF) == 0xFF;
            if (!raw || len % SECTOR != 0) {
                // A cooked 2048-byte image: CD001 right at sector 16 * 2048.
                byte[] v = new byte[6];
                raf.seek(16L * 2048);
                raf.readFully(v);
                if (v[0] == 1 && new String(v, 1, 5, StandardCharsets.US_ASCII).equals("CD001")) return "isoNotRaw";
                return "notRom";
            }
            byte[] pvd = new byte[6];
            raf.seek(16L * SECTOR + 24);
            raf.readFully(pvd);
            if (pvd[0] != 1 || !new String(pvd, 1, 5, StandardCharsets.US_ASCII).equals("CD001")) return "notRom";
            return null;
        } catch (IOException e) {
            return "notRom";
        }
    }

    /** Boot executable named in SYSTEM.CNF, e.g. "SLUS_005.94" (null if not found). */
    static String bootExe(File raw) {
        try (RandomAccessFile raf = new RandomAccessFile(raw, "r")) {
            byte[] pvd = readData(raf, 16);
            int rootLba = le32(pvd, 156 + 2);
            int rootLen = le32(pvd, 156 + 10);
            int sectors = Math.max(1, Math.min(16, (rootLen + 2047) / 2048));
            for (int s = 0; s < sectors; s++) {
                byte[] dir = readData(raf, rootLba + s);
                int p = 0;
                while (p < 2048) {
                    int len = dir[p] & 0xFF;
                    if (len == 0) break;
                    int nameLen = dir[p + 32] & 0xFF;
                    String name = new String(dir, p + 33, Math.min(nameLen, 2048 - p - 33), StandardCharsets.US_ASCII);
                    if (name.toUpperCase(Locale.ROOT).startsWith("SYSTEM.CNF")) {
                        byte[] cnf = readData(raf, le32(dir, p + 2));
                        Matcher m = Pattern.compile("BOOT\\s*=\\s*cdrom:\\\\?([A-Za-z0-9_.]+)", Pattern.CASE_INSENSITIVE)
                                .matcher(new String(cnf, StandardCharsets.US_ASCII));
                        return m.find() ? m.group(1).toUpperCase(Locale.ROOT) : null;
                    }
                    p += len;
                }
            }
        } catch (Exception e) {
            Log.w(TAG, "bootExe", e);
        }
        return null;
    }

    private static byte[] readData(RandomAccessFile raf, int lba) throws IOException {
        byte[] b = new byte[2048];
        raf.seek((long) lba * SECTOR + 24);
        raf.readFully(b);
        return b;
    }

    private static int le32(byte[] b, int o) {
        return (b[o] & 0xFF) | (b[o + 1] & 0xFF) << 8 | (b[o + 2] & 0xFF) << 16 | (b[o + 3] & 0xFF) << 24;
    }

    private static List<String> cueFiles(File cue) {
        List<String> names = new ArrayList<>();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(cue), StandardCharsets.UTF_8))) {
            Pattern p = Pattern.compile("^\\s*FILE\\s+\"?(.+?)\"?\\s+(BINARY|MOTOROLA|WAVE|MP3)\\s*$", Pattern.CASE_INSENSITIVE);
            String line;
            while ((line = r.readLine()) != null) {
                Matcher m = p.matcher(line);
                if (m.find()) names.add(new File(m.group(1).replace('\\', '/')).getName());
            }
        } catch (IOException ignored) {}
        return names;
    }

    private static File byName(String name, List<File> files) {
        String want = RomInbox.safe(name).toLowerCase(Locale.ROOT);
        for (File f : files) if (f.getName().toLowerCase(Locale.ROOT).equals(want)) return f;
        return null;
    }

    private static File firstTrack(File cue, List<File> bins) {
        List<String> names = cueFiles(cue);
        if (names.isEmpty()) return null;
        return byName(names.get(0), bins);
    }

    private static boolean belongsToSomeCue(File bin, List<File> cues) {
        for (File cue : cues) {
            for (String n : cueFiles(cue)) {
                if (RomInbox.safe(n).equalsIgnoreCase(bin.getName())) return true;
            }
        }
        return false;
    }

    /** Moves src to dst (same filesystem), replacing dst. */
    static boolean move(File src, File dst) {
        dst.getParentFile().mkdirs();
        dst.delete();
        return src.renameTo(dst);
    }
}
