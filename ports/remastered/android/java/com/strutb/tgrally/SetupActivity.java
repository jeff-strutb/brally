package com.strutb.tgrally;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.res.Configuration;
import android.database.Cursor;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The first launch of a release, which has none of the games' data in it: asks for the player's own
 * copies in the system's file browser and makes the data from them, in the app's own folder, as
 * ports/setup's windows do on a computer. The work is ports/setup/core (setup_android.c).
 *
 * It is a process of its own (the manifest): the games' loaders convert the data in it, and the
 * game starts in a fresh one.
 */
public final class SetupActivity extends Activity {
    private static final int N = 4;                     /* setup_android.c's order */
    private static final String[] TITLE = {
        "Boss Rally: disc image (.bin)", "Boss Rally: cue sheet (.cue)",
        "Top Gear Rally (USA): cartridge ROM", "Top Gear Rally (Japan): cartridge ROM" };
    private static final int[] ORDER = { 2, 3, 0, 1 };  /* as they are shown */

    private static final class Row {
        Uri uri;
        ParcelFileDescriptor file;
        String name = "", said = "No file chosen";
        boolean checking, ok;
        int asked;                                      /* which choice the check under way is of */
        TextView line;
    }

    private static SetupActivity shown;
    private final Row[] rows = new Row[N];
    private final Handler ui = new Handler(Looper.getMainLooper());
    private Button go, stop;
    private ProgressBar bar;
    private TextView status;
    private boolean working, stopping, updating;

    static { System.loadLibrary("remastered"); }

    /* setup_android.c */
    private static native String expected(int row);
    /* { "1" or "0", the MD5, a note } */
    private static native String[] check(int row, String path);
    /* null when done, else why not. files null: the data that is there converted again */
    private static native String run(String[] files, String data, String stamp, String sitesUsa, String sitesJpn, boolean unchecked);
    private static native void cancel();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        shown = this;
        for (int i = 0; i < N; i++)
            rows[i] = new Row();
        if (new File(LaunchActivity.data(this), "setup.txt").exists() && !LaunchActivity.ready(this)) {
            updating = true;                            /* another version of the app made it */
            work();
            return;
        }
        files();
        for (int i = 0; state != null && i < N; i++) {
            Uri u = state.getParcelable("file" + i);
            if (u != null)
                choose(i, u);
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        for (int i = 0; i < N; i++)
            out.putParcelable("file" + i, rows[i].uri);
    }

    @Override
    protected void onDestroy() {
        if (shown == this)
            shown = null;
        super.onDestroy();
    }

    /* ---- the page ---- */
    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private LinearLayout page() {
        LinearLayout l = new LinearLayout(this);
        ScrollView s = new ScrollView(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(dp(24), dp(24), dp(24), dp(24));
        s.setFillViewport(true);
        s.addView(l);
        s.setOnApplyWindowInsetsListener((v, in) -> {   /* (clear of the bars and the camera) */
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets b = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(b.left, b.top, b.right, b.bottom);
            } else {
                v.setPadding(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(), in.getSystemWindowInsetRight(),
                        in.getSystemWindowInsetBottom());
            }
            return in;
        });
        setContentView(s);
        return l;
    }

    private TextView text(ViewGroup to, String s, float size, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        if (bold)
            t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setPadding(0, dp(6), 0, dp(6));
        to.addView(t);
        return t;
    }

    private Button button(ViewGroup to, String s, View.OnClickListener on) {
        Button b = new Button(this);
        b.setText(s);
        b.setAllCaps(false);
        b.setOnClickListener(on);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.gravity = Gravity.END;
        to.addView(b, p);
        return b;
    }

    /* ---- 1: the player's files ---- */
    private void files() {
        LinearLayout l = page();
        text(l, "Your copies of the games", 22, true);
        text(l, "The games' data is copyrighted, so it is not included. The first time you play, it is made from your own copies: "
                + "ROMs of the Top Gear Rally (USA) and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image "
                + "of the retail Boss Rally CD (choose the .bin and the .cue each).", 15, false);
        for (int i : ORDER) {
            LinearLayout h = new LinearLayout(this);
            h.setGravity(Gravity.CENTER_VERTICAL);
            TextView t = text(h, TITLE[i], 15, true);
            t.setLayoutParams(new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            button(h, "Choose...", v -> pick(i));
            l.addView(h);
            text(l, "Expected MD5  " + expected(i), 12, false).setTypeface(Typeface.MONOSPACE);
            rows[i].line = text(l, "", 12, false);
            rows[i].line.setTypeface(Typeface.MONOSPACE);
        }
        go = button(l, "Set Up", v -> setUp());
        show();
    }

    private void show() {
        boolean all = true;
        for (int i = 0; i < N; i++) {
            Row r = rows[i];
            r.line.setText(r.said);
            r.line.setTextColor(r.uri == null || r.checking ? 0xFF808080 : r.ok ? 0xFF30A050 : 0xFFE04040);
            /* the ROMs must be the right ones: the games' own code reads them here */
            all &= r.uri != null && !r.checking && (r.ok || i < 2);
        }
        go.setEnabled(all);
    }

    private void pick(int i) {
        Intent p = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try {
            startActivityForResult(p, i);
        } catch (ActivityNotFoundException e) {
            rows[i].said = "This device has no file browser to choose a file with";
            show();
        }
    }

    @Override
    protected void onActivityResult(int i, int result, Intent d) {
        super.onActivityResult(i, result, d);
        if (result == RESULT_OK && d != null && d.getData() != null && i >= 0 && i < N && !working)
            choose(i, d.getData());
    }

    private void choose(int i, Uri u) {
        Row r = rows[i];
        int asked = ++r.asked;
        r.uri = u;
        r.checking = true;
        r.ok = false;
        r.name = name(u);
        r.said = r.name + ": checking...";
        show();
        new Thread(() -> {
            ParcelFileDescriptor f = null;
            String said;
            boolean ok = false;
            try {
                f = open(i, u);
                String[] c = check(i, "fd:" + f.getFd());
                ok = c[0].equals("1");
                said = r.name + "\nYour file's MD5  " + c[1] + (ok ? "  ✓ matches" : "  ✗ does not match") + (c[2].isEmpty() ? "" : "\n" + c[2]);
            } catch (IOException | RuntimeException e) {
                said = r.name + "\nIt cannot be read: " + e.getMessage();
            }
            ParcelFileDescriptor file = f;
            String line = said;
            boolean good = ok;
            ui.post(() -> {
                if (r.asked != asked || working) {      /* (another was chosen since) */
                    close(file);
                    return;
                }
                close(r.file);
                r.file = file;
                if (file == null)
                    r.uri = null;
                r.checking = false;
                r.ok = good;
                r.said = line;
                show();
            });
        }).start();
    }

    private static void close(ParcelFileDescriptor f) {
        try {
            if (f != null)
                f.close();
        } catch (IOException e) {
            /* it was only read */
        }
    }

    private String name(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0))
                return c.getString(0);
        } catch (RuntimeException e) {
            /* it has no name to show */
        }
        return "Your file";
    }

    /* The file as it is, read in place. One that comes as a stream (from a cloud drive, say) is kept
     * in the app's cache until the setup is done */
    private ParcelFileDescriptor open(int i, Uri u) throws IOException {
        ParcelFileDescriptor f = getContentResolver().openFileDescriptor(u, "r");
        if (f == null)
            throw new IOException("the file is gone");
        try {
            Os.lseek(f.getFileDescriptor(), 0, OsConstants.SEEK_SET);
            if (OsConstants.S_ISREG(Os.fstat(f.getFileDescriptor()).st_mode))
                return f;
        } catch (ErrnoException e) {
            /* a stream */
        }
        File to = new File(getCacheDir(), "chosen" + i);
        byte[] b = new byte[1 << 16];
        try (InputStream in = new ParcelFileDescriptor.AutoCloseInputStream(f); OutputStream o = new FileOutputStream(to)) {
            for (int n; (n = in.read(b)) > 0; )
                o.write(b, 0, n);
        }
        return ParcelFileDescriptor.open(to, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    private String mismatched(String between) {
        StringBuilder s = new StringBuilder();
        for (Row r : rows)
            if (!r.ok)
                s.append(s.length() > 0 ? between : "").append(r.name);
        return s.toString();
    }

    /* ---- 2: the data ---- */
    private void setUp() {
        String bad = mismatched("\n");
        if (bad.isEmpty()) {
            work();
            return;
        }
        new AlertDialog.Builder(this).setTitle("Use files that do not match?")
                .setMessage(bad + "\n\nThis may be another version of the game, a modified copy or a bad dump: the setup may fail, "
                        + "or the game may not work properly.")
                .setNegativeButton("Cancel", null).setPositiveButton("Use Anyway", (d, w) -> work()).show();
    }

    private void work() {
        LinearLayout l = page();
        String[] from = updating ? null : new String[N];
        boolean unchecked = !updating && !mismatched("").isEmpty();
        working = true;
        stopping = false;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        text(l, updating ? "Updating Top Gear Rally Remastered" : "Setting up Top Gear Rally Remastered", 22, true);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        l.addView(bar);
        status = text(l, "Starting", 15, false);
        text(l, "Keep the app open until this is done.", 15, false);
        stop = updating ? null : button(l, "Cancel", v -> {
            stopping = true;
            stop.setEnabled(false);
            status.setText("Stopping...");
            cancel();
        });
        for (int i = 0; from != null && i < N; i++)
            from[i] = "fd:" + rows[i].file.getFd();
        /* (the stack the game's own thread has: the games' loaders run on it) */
        new Thread(null, () -> {
            String e;
            try {
                e = run(from, LaunchActivity.data(this).getAbsolutePath(), LaunchActivity.stamp(this), asset("usa.sites"), asset("jpn.sites"),
                        unchecked);
            } catch (IOException x) {
                e = "" + x.getMessage();
            }
            String err = e;
            ui.post(() -> done(err));
        }, "setup", 16 << 20).start();
    }

    /* a file of the package's, as a file */
    private String asset(String name) throws IOException {
        File to = new File(getCacheDir(), name);
        byte[] b = new byte[1 << 16];
        try (InputStream i = getAssets().open(name); OutputStream o = new FileOutputStream(to)) {
            for (int n; (n = i.read(b)) > 0; )
                o.write(b, 0, n);
        }
        return to.getAbsolutePath();
    }

    /* called by setup_android.c, on the setup's thread; s null: the same as before */
    static void progress(double f, String s) {
        SetupActivity a = shown;
        if (a != null)
            a.ui.post(() -> {
                if (!a.working)
                    return;
                a.bar.setProgress((int) (f * 1000));
                if (s != null && !a.stopping)
                    a.status.setText(s);
            });
    }

    /* ---- 3: the result ---- */
    private void done(String err) {
        working = false;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (err != null && stopping) {
            files();
            return;
        }
        if (err != null) {
            LinearLayout l = page();
            String bad = updating ? "" : mismatched(", ");
            text(l, "Top Gear Rally Remastered could not be set up", 22, true);
            text(l, "Error: " + err, 15, false).setTextColor(0xFFE04040);
            if (!bad.isEmpty())
                text(l, "Files that do not match were used (" + bad + "), which is the likely cause. Choose the matching dumps and try "
                        + "again.", 15, false);
            button(l, "Back", v -> {
                updating = false;
                files();
            });
            return;
        }
        File[] kept = getCacheDir().listFiles((d, n) -> n.startsWith("chosen") || n.endsWith(".sites"));
        for (File f : kept == null ? new File[0] : kept)
            f.delete();
        if (updating) {
            play();
            return;
        }
        for (Row r : rows)
            close(r.file);
        LinearLayout l = page();
        text(l, "Top Gear Rally Remastered is ready", 22, true);
        text(l, "The files you chose are no longer needed to play. You can archive them or remove them from this device.", 15, true);
        text(l, "Keep a copy somewhere: the games' data is inside the app, so uninstalling the app deletes it, and you would need the "
                + "files again. Updates to the app do not need them.", 15, false);
        button(l, "Play", v -> play());
    }

    private void play() {
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    @Override
    public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);                /* (the page fits itself to the screen) */
    }
}
