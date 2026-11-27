package com.mgsnative.wear;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Entry point. The game never ships with the discs: if Disc 1 is not on the watch yet, this shows
 * the transfer screen (Wi-Fi QR, the watch's own network, or the companion phone app over
 * Bluetooth) and starts {@link WearMGSActivity} once the player's own disc is installed.
 */
public class MgsLauncherActivity extends Activity {
    private boolean launched;  // WearMGSActivity already started (inbox callback + onResume race)
    private RomInbox inbox;
    private RomTransferView transfer;

    /** Exact Disc 1 names engine/mgs_main.cpp (findDiscImage) accepts, in its order. */
    private static final String[] DISC1_NAMES = {
        "mgs1.bin",
        "mgs_disc1.bin",
        "Metal Gear Solid (USA) (Disc 1).bin",
        "metal_gear_solid_disc1.bin",
        "mgs1.cue",
        "Metal Gear Solid (USA) (Disc 1).cue"
    };

    /** Where the transfer installs the discs: getExternalFilesDir(null)/discs. */
    static File discDir(Context c) {
        File ext = c.getExternalFilesDir(null);
        return new File(ext != null ? ext : c.getFilesDir(), "discs");
    }

    /** Same folders as findDiscImage in engine/mgs_main.cpp. */
    private static List<File> searchDirs(Context c) {
        List<File> dirs = new ArrayList<>();
        dirs.add(c.getFilesDir());
        dirs.add(discDir(c));
        dirs.add(new File("/sdcard/mgs"));
        dirs.add(new File("/storage/emulated/0/mgs"));
        dirs.add(new File("/sdcard/Download"));
        dirs.add(new File("/storage/emulated/0/Download"));
        return dirs;
    }

    /** Mirrors the native lookup: exact names first, then the same loose name match. */
    static boolean hasDisc1(Context c) {
        List<File> dirs = searchDirs(c);
        for (File dir : dirs) {
            for (String name : DISC1_NAMES) {
                File f = new File(dir, name);
                if (f.isFile() && f.canRead()) return true;
            }
        }
        for (File dir : dirs) {
            File[] files = dir.listFiles();
            if (files == null) continue;
            for (File f : files) {
                if (f.isFile() && looksLikeDisc1(f.getName())) return true;
            }
        }
        return false;
    }

    private static boolean looksLikeDisc1(String name) {
        String n = name.toLowerCase(Locale.ROOT);
        if (!(n.endsWith(".bin") || n.endsWith(".cue") || n.endsWith(".iso"))) return false;
        if (n.contains("disc 2") || n.contains("disc2") || n.contains("disc_2") || n.contains("mgs2")) return false;
        return name.contains("Disc 1") || name.contains("disc1") || name.contains("mgs1")
                || name.contains("MGS1") || name.contains("Metal Gear");
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (!tryStart()) showTransfer();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // A disc pushed with adb while this screen is open is picked up when the watch wakes.
        if (transfer != null) tryStart();
    }

    @Override
    protected void onDestroy() {
        if (inbox != null) inbox.stop();
        super.onDestroy();
    }

    private void showTransfer() {
        transfer = new RomTransferView(this);
        setContentView(transfer);
        inbox = new RomInbox(this, discDir(this), transfer.listener(file ->
                transfer.postDelayed(() -> {
                    if (!tryStart()) transfer.setStatus(RomTransferView.failText(), RomTransferView.ERR);
                }, 600)));
        transfer.bind(inbox);
        inbox.start();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (inbox != null) inbox.onRequestPermissionsResult(requestCode, permissions, grantResults);
    }

    private boolean tryStart() {
        if (launched) return true;
        // No build ever carries the discs: they only come from the player (transfer or adb push).
        if (!hasDisc1(this)) return false;
        if (inbox != null) { inbox.stop(); inbox = null; }
        launched = true;
        Intent game = new Intent(this, WearMGSActivity.class);
        if (getIntent() != null && getIntent().getExtras() != null) game.putExtras(getIntent().getExtras());
        startActivity(game);
        finish();
        return true;
    }
}
