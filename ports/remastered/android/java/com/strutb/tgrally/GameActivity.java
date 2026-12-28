package com.strutb.tgrally;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.RelativeLayout;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The game's one activity: SDL's, which runs the program on a thread of its own and brings it
 * keys, controllers and sound, with what host_android.c needs beyond that: the whole screen, its
 * fastest rate, the window's coming and going told in time, the touch controls (TouchView), the
 * Back gesture, the other programs' sound, and Boss Rally's disc as files (in a build with the
 * games' data in its package; a release's is made on the phone: SetupActivity).
 */
public final class GameActivity extends SDLActivity {
    private static final String TAG = "tgrally";
    private static final int BACK_MS = 80;              /* how long Back is held as a key */

    private boolean resumed;
    private AudioManager sound;
    private AudioFocusRequest soundAsked;
    private TouchView touch;
    private static WifiManager.MulticastLock network;

    /* host_android.c */
    static native void begin(String files, String apk, AssetManager assets);    /* once the program is loaded */
    static native void play(String[] arguments);        /* the program: it does not come back */
    static native void setting(String name, String value);
    static native void seen(boolean on);                /* the activity is on the screen */
    static native void focus(boolean on);               /* it is what the player uses */
    static native void window(Surface surface, int width, int height);  /* null: it is taken away on return */
    static native void back(boolean down);
    static native void quiet(boolean on);               /* another program has the sound */
    /* (the touch controls': TouchView) */
    static native int touching();
    static native void wheel(boolean gas, float steer, boolean brake);
    static native void tap(float u, float v);
    static native void swipe(float dx, float dy);
    static native void pause();
    static native void backButton();
    static native void pointer(float u, float v, int buttons);
    static native void lowpass(int hz);

    /* ---- SDL's start, for a program in one library with SDL inside ---- */
    @Override
    protected String[] getLibraries() {
        return new String[] { "remastered" };
    }

    @Override
    public void loadLibraries() {
        super.loadLibraries();
        begin(getFilesDir().getAbsolutePath(), getPackageCodePath(), getAssets());
    }

    /* A build that can be debugged takes the program's arguments and environment from what starts it:
     * am start -n com.strutb.tgrally/.GameActivity --es args "--frames 600" --es env "RM_LOG=1" */
    @Override
    protected void main() {
        String args = "", env = "";
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0 && getIntent() != null) {
            args = extra("args");
            env = extra("env");
        }
        for (String s : env.split(" ")) {
            int at = s.indexOf('=');
            if (at > 0)
                setting(s.substring(0, at), s.substring(at + 1));
        }
        if (LaunchActivity.stamp(this) == null)
            disc();
        play(args.isEmpty() ? new String[0] : args.split(" "));
    }

    private String extra(String name) {
        String s = getIntent().getStringExtra(name);
        return s == null ? "" : s.trim();
    }

    /* ---- Boss Rally's disc: files, which it opens by name. Put in the app's folder the first time
     * this package runs, all of it or nothing ---- */
    private void disc() {
        SharedPreferences kept = getPreferences(MODE_PRIVATE);
        File to = new File(getFilesDir(), "disc"), made = new File(getFilesDir(), "disc.new");
        long now;
        try {
            now = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        } catch (PackageManager.NameNotFoundException e) {
            now = 0;
        }
        if (to.isDirectory() && kept.getLong("disc", -1) == now)
            return;
        remove(made);
        try {
            copy("disc", made);
        } catch (IOException e) {
            Log.e(TAG, "Boss Rally's disc cannot be put in the app's folder", e);
            remove(made);
            return;
        }
        remove(to);
        if (made.renameTo(to))
            kept.edit().putLong("disc", now).commit();
    }

    private static void remove(File f) {
        File[] in = f.listFiles();
        if (in != null)
            for (File g : in)
                remove(g);
        f.delete();
    }

    private void copy(String from, File to) throws IOException {
        String[] in = getAssets().list(from);
        if (in != null && in.length > 0) {              /* a folder (an empty one is not in a package) */
            if (!to.isDirectory() && !to.mkdirs())
                throw new IOException("no folder " + to);
            for (String name : in)
                copy(from + "/" + name, new File(to, name));
            return;
        }
        byte[] b = new byte[1 << 16];
        try (InputStream i = getAssets().open(from, AssetManager.ACCESS_STREAMING); OutputStream o = new FileOutputStream(to)) {
            for (int n; (n = i.read(b)) > 0; )
                o.write(b, 0, n);
        }
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new GameSurface(context);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (!LaunchActivity.ready(this)) {      /* (started by name, not by its icon) */
            startActivity(new Intent(this, SetupActivity.class));
            finish();
            return;
        }
        if (mBrokenLibraries)
            return;
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
        sound = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wifi != null) {
            network = wifi.createMulticastLock(TAG);
            network.setReferenceCounted(false);
        }
        touch = new TouchView(this, mSurface);
        mLayout.addView(touch, new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.MATCH_PARENT, RelativeLayout.LayoutParams.MATCH_PARENT));
        if (Build.VERSION.SDK_INT >= 33)        /* (before that Back is a key, and SDL's) */
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, GameActivity::goBack);
        fastest();
    }

    /* ---- the screen ---- */
    /* SDL's word for "full screen" or "not": this game is never anything else. The manifest says
     * how it is held */
    @Override
    protected boolean sendCommand(int command, Object data) {
        if (command != COMMAND_CHANGE_WINDOW_STYLE)
            return super.sendCommand(command, data);
        runOnUiThread(this::wholeScreen);
        return true;
    }

    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
    }

    @SuppressWarnings("deprecation")
    private void wholeScreen() {
        Window w = getWindow();
        WindowManager.LayoutParams a = w.getAttributes();
        if (Build.VERSION.SDK_INT >= 28) {
            int mode = Build.VERSION.SDK_INT >= 30 ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                    : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            if (a.layoutInDisplayCutoutMode != mode) {
                a.layoutInDisplayCutoutMode = mode;
                w.setAttributes(a);
            }
        }
        if (Build.VERSION.SDK_INT >= 30) {
            w.setDecorFitsSystemWindows(false);
            WindowInsetsController c = w.getDecorView().getWindowInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        } else {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }

    /* The display's highest rate at the size it has now is asked for; its rate is the pictures' */
    @SuppressWarnings("deprecation")
    float fastest() {
        Display d = getWindowManager().getDefaultDisplay();
        Display.Mode now = d.getMode(), best = now;
        for (Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()
                    && m.getRefreshRate() > best.getRefreshRate())
                best = m;
        WindowManager.LayoutParams a = getWindow().getAttributes();
        if (a.preferredDisplayModeId != best.getModeId()) {
            a.preferredDisplayModeId = best.getModeId();
            getWindow().setAttributes(a);
        }
        return best.getRefreshRate();
    }

    @Override
    public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        if (!mBrokenLibraries)
            fastest();                          /* (a phone that was unfolded has another display) */
    }

    /* the gesture has no length; a key is held a moment, or a game that looks at it now and then misses it */
    private static void goBack() {
        back(true);
        new Handler(Looper.getMainLooper()).postDelayed(() -> back(false), BACK_MS);
    }

    /* Back comes as a key too where the callback above has it already */
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (Build.VERSION.SDK_INT >= 33 && e.getKeyCode() == KeyEvent.KEYCODE_BACK)
            return false;
        return super.dispatchKeyEvent(e);
    }

    /* ---- into the background and back ---- */
    @Override
    protected void onStart() {
        if (!mBrokenLibraries)
            seen(true);
        super.onStart();
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        used(hasWindowFocus());
    }

    @Override
    public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has)
            wholeScreen();
        used(has && resumed);
    }

    @Override
    protected void onPause() {
        resumed = false;
        used(false);
        super.onPause();
    }

    @Override
    protected void onStop() {
        if (!mBrokenLibraries)
            seen(false);
        super.onStop();
    }

    private void used(boolean on) {
        if (mBrokenLibraries)
            return;
        if (!on && touch != null)
            touch.reset();                      /* with nothing held */
        focus(on);
        if (sound == null)
            return;
        if (!on) {
            if (soundAsked != null)
                sound.abandonAudioFocusRequest(soundAsked);
            soundAsked = null;
        } else if (soundAsked == null) {
            quiet(false);
            /* music the player has on, and a call he is in, are left alone: the game is heard with them */
            if (sound.isMusicActive() || sound.getMode() != AudioManager.MODE_NORMAL)
                return;
            soundAsked = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build())
                    .setOnAudioFocusChangeListener(GameActivity::soundChanged).build();
            sound.requestAudioFocus(soundAsked);
        }
    }

    /* (what may go on more quietly the system turns down itself) */
    private static void soundChanged(int how) {
        if (how == AudioManager.AUDIOFOCUS_GAIN)
            quiet(false);
        else if (how == AudioManager.AUDIOFOCUS_LOSS || how == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
            quiet(true);
    }

    /* ---- called by host_android.c, from any thread ---- */
    /* whether what others send to the whole network is to reach the phone (network play) */
    static void multicast(boolean on) {
        WifiManager.MulticastLock l = network;
        if (l == null)
            return;
        if (on)
            l.acquire();
        else if (l.isHeld())
            l.release();
    }

    /* the program has come to its end */
    static void over() {
        Activity a = mSingleton;
        if (a != null)
            a.finishAndRemoveTask();
    }
}
