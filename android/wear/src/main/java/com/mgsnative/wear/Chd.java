package com.mgsnative.wear;

import java.io.File;

/** .chd -> raw .bin through libchdr (native library "chdconv"). */
final class Chd {

    private Chd() {}

    private static final boolean LOADED;
    static {
        boolean ok;
        try {
            System.loadLibrary("chdconv");
            ok = true;
        } catch (Throwable t) {
            ok = false;
        }
        LOADED = ok;
    }

    static boolean available() { return LOADED; }

    /** progress is a RomInbox.Progress; the native side calls its update(int). */
    private static native int convert(String chd, String bin, Object progress);

    static void toBin(File chd, File bin, RomInbox.Progress progress) throws RomInbox.Refused {
        if (!LOADED) throw new RomInbox.Refused("chdUnsupported");
        int rc = convert(chd.getAbsolutePath(), bin.getAbsolutePath(), progress);
        if (rc != 0) {
            bin.delete();
            throw new RomInbox.Refused("chdFail");
        }
    }
}
