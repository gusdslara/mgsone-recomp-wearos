package com.mgsnative.wear;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Entry point of the phone app. The app never ships with the game: the player picks their own
 * Metal Gear Solid (USA) disc images (.bin/.cue, .chd or .iso, Disc 1 and optionally Disc 2) with
 * the system's file picker. They are checked and installed the way the watch's transfer does it
 * ({@link RomInboxConfig#install}), then {@link WearMGSActivity} starts.
 */
public class PhoneSetupActivity extends Activity {
    private static final int PICK = 1;
    private static final int ACCENT = RomInboxConfig.ACCENT;

    private TextView status;
    private Button pick;
    private boolean busy;

    private static boolean pt() {
        return "pt".equals(Locale.getDefault().getLanguage());
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (MgsLauncherActivity.hasDisc1(this)) {
            startGame();
            return;
        }
        boolean pt = pt();
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        int pad = dp(28);
        root.setPadding(pad, pad, pad, pad);
        root.setBackgroundColor(Color.BLACK);

        TextView title = new TextView(this);
        title.setText(RomInboxConfig.GAME);
        title.setTextColor(ACCENT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView body = new TextView(this);
        body.setText(pt
                ? "Escolha as imagens do seu próprio disco de Metal Gear Solid (USA): o Disc 1 "
                  + "(.bin e .cue, .chd ou .iso) e, se quiser, o Disc 2. Elas ficam só neste aparelho."
                : "Pick the images of your own Metal Gear Solid (USA) disc: Disc 1 (.bin and .cue, "
                  + ".chd or .iso) and, if you like, Disc 2. They stay on this device.");
        body.setTextColor(Color.argb(220, 255, 255, 255));
        body.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        body.setGravity(Gravity.CENTER);
        body.setLineSpacing(0f, 1.2f);
        body.setPadding(0, dp(12), 0, dp(20));
        body.setMaxWidth(dp(520));
        root.addView(body);

        pick = new Button(this);
        pick.setText(pt ? "Escolher arquivos" : "Choose files");
        pick.setAllCaps(false);
        pick.setTextColor(Color.BLACK);
        pick.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(ACCENT);
        shape.setCornerRadius(dp(24));
        pick.setBackground(shape);
        pick.setMinHeight(dp(48));
        pick.setPadding(dp(28), 0, dp(28), 0);
        pick.setOnClickListener(v -> openPicker());
        root.addView(pick, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, dp(48)));

        status = new TextView(this);
        status.setTextColor(Color.argb(200, 255, 255, 255));
        status.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, dp(16), 0, 0);
        root.addView(status);

        setContentView(root);
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private void openPicker() {
        if (busy) return;
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(i, PICK);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PICK || resultCode != RESULT_OK || data == null) return;
        List<Uri> uris = new ArrayList<>();
        ClipData clip = data.getClipData();
        if (clip != null) {
            for (int i = 0; i < clip.getItemCount(); i++) uris.add(clip.getItemAt(i).getUri());
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        if (!uris.isEmpty()) install(uris);
    }

    private void setStatus(String text, boolean error) {
        runOnUiThread(() -> {
            status.setText(text);
            status.setTextColor(error ? Color.rgb(255, 120, 110) : Color.argb(200, 255, 255, 255));
        });
    }

    private void install(List<Uri> uris) {
        busy = true;
        pick.setEnabled(false);
        final boolean pt = pt();
        new Thread(() -> {
            // Staged beside the disc folder: installing renames, which only works on one filesystem.
            File target = MgsLauncherActivity.discDir(this);
            File staging = new File(target.getParentFile(), "staging");
            deleteTree(staging);
            staging.mkdirs();
            List<File> staged = new ArrayList<>();
            try {
                byte[] buffer = new byte[1 << 20];
                for (int n = 0; n < uris.size(); n++) {
                    Uri uri = uris.get(n);
                    String name = displayName(uri);
                    if (!Ps1Disc.isDiscFile(name)) continue;
                    File out = new File(staging, new File(name).getName());
                    long total = 0;
                    try (InputStream in = getContentResolver().openInputStream(uri);
                         OutputStream os = new FileOutputStream(out)) {
                        if (in == null) continue;
                        int r;
                        while ((r = in.read(buffer)) > 0) {
                            os.write(buffer, 0, r);
                            total += r;
                            if ((total & ((32L << 20) - 1)) < r) {
                                setStatus((pt ? "Copiando " : "Copying ") + name + " (" + (total >> 20) + " MB)", false);
                            }
                        }
                    }
                    staged.add(out);
                }
                if (staged.isEmpty()) {
                    setStatus(pt ? "Nenhuma imagem de disco entre os arquivos escolhidos."
                                 : "None of the chosen files is a disc image.", true);
                } else {
                    setStatus(pt ? "Conferindo o disco..." : "Checking the disc...", false);
                    target.mkdirs();
                    RomInboxConfig.install(staged, target, pct ->
                            setStatus((pt ? "Instalando " : "Installing ") + pct + "%", false));
                    if (MgsLauncherActivity.hasDisc1(this)) {
                        runOnUiThread(this::startGame);
                    } else {
                        setStatus(pt ? "Disc 2 instalado. Falta o Disc 1." : "Disc 2 installed. Disc 1 is still needed.", true);
                    }
                }
            } catch (RomInbox.Refused refused) {
                android.util.Log.w("PhoneSetup", "disc refused: " + refused.key);
                setStatus(Page.t(pt ? "pt" : "en", refused.key), true);
            } catch (Exception e) {
                setStatus((pt ? "Não foi possível copiar: " : "Could not copy: ") + e.getMessage(), true);
            } finally {
                deleteTree(staging);
                runOnUiThread(() -> {
                    busy = false;
                    if (pick != null) pick.setEnabled(true);
                });
            }
        }, "disc-install").start();
    }

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String name = c.getString(0);
                if (name != null) return name;
            }
        } catch (Exception ignored) {}
        String last = uri.getLastPathSegment();
        return last != null ? last : "disc.bin";
    }

    private static void deleteTree(File f) {
        File[] children = f.listFiles();
        if (children != null) for (File c : children) deleteTree(c);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    private void startGame() {
        Intent game = new Intent(this, WearMGSActivity.class);
        startActivity(game);
        finish();
    }
}
