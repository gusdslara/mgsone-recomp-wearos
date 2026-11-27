package com.mgsnative.wear;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Game specific rules for the disc transfer (Wi-Fi, watch network or Bluetooth): the player's own
 * Metal Gear Solid (USA) discs, installed as discs/mgs1.bin and discs/mgs2.bin, the first names
 * engine/mgs_main.cpp (findDiscImage) looks for in getExternalFilesDir(null)/discs.
 */
final class RomInboxConfig {
    private RomInboxConfig() {}

    static final String GAME = "Metal Gear Solid";
    static final int ACCENT = 0xFF7FD36B;  // codec green
    static final String ACCEPT = ".bin,.cue,.chd,.iso,.img,application/octet-stream";
    static final long MAX_UPLOAD = 900L << 20;
    static final boolean MULTI = true;

    /** Boot executables in SYSTEM.CNF (engine/ps1Runtime/src/games/mgs_disc.cpp). */
    static final String DISC1_EXE = "SLUS_005.94";
    static final String DISC2_EXE = "SLUS_007.76";
    static final String DISC1_FILE = "mgs1.bin";
    static final String DISC2_FILE = "mgs2.bin";

    static String hint(String lang) {
        return "pt".equals(lang)
                ? "Envie o Disco 1 (e o Disco 2, se quiser) do seu Metal Gear Solid (USA) como .bin + .cue ou .chd. Arquivos .zip não funcionam: descompacte antes."
                : "Send Disc 1 (and Disc 2 if you want) of your Metal Gear Solid (USA) as .bin + .cue or .chd. .zip files do not work: extract them first.";
    }

    static boolean wants(String name, long size) {
        return Ps1Disc.isDiscFile(name) && size > 0 && size <= MAX_UPLOAD;
    }

    static String refuseKey(String name, long size) { return Ps1Disc.refuseKey(name); }

    /** A .chd becomes a raw .bin next to it before it is deleted: room for ~2.5x its size. */
    static long extraSpace(String name, long size) {
        String n = name == null ? "" : name.toLowerCase(Locale.ROOT);
        return n.endsWith(".chd") ? size * 5 / 2 : 0;
    }

    static File install(List<File> staged, File targetDir, RomInbox.Progress p) throws RomInbox.Refused {
        List<File> raws = Ps1Disc.rawImages(staged, p);
        // Identify every disc first, so a batch with a wrong disc installs nothing.
        List<File> sources = new ArrayList<>();
        List<File> dests = new ArrayList<>();
        for (File raw : raws) {
            String exe = Ps1Disc.bootExe(raw);
            String dest;
            if (DISC1_EXE.equals(exe)) dest = DISC1_FILE;
            else if (DISC2_EXE.equals(exe)) dest = DISC2_FILE;
            else throw new RomInbox.Refused("wrongGame");
            File d = new File(targetDir, dest);
            if (dests.contains(d)) continue;  // the same disc sent twice: keep the first
            sources.add(raw);
            dests.add(d);
        }
        for (int i = 0; i < sources.size(); i++) {
            if (!Ps1Disc.move(sources.get(i), dests.get(i))) throw new RomInbox.Refused("cut");
        }
        File disc1 = new File(targetDir, DISC1_FILE);
        // A Disc 2 sent alone stays installed; the game still needs Disc 1 to boot.
        if (!disc1.isFile()) throw new RomInbox.Refused("needDisc1");
        return disc1;
    }
}
