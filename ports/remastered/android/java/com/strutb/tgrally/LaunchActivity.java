package com.strutb.tgrally;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

/**
 * What the icon starts: the game, or, in a release (no games' data in it) that has not been set up on
 * this phone, the setup (SetupActivity). It shows nothing itself.
 */
public final class LaunchActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Intent i = new Intent(this, ready(this) ? GameActivity.class : SetupActivity.class);
        if (getIntent().getExtras() != null)
            i.putExtras(getIntent().getExtras());
        startActivity(i);
        finish();
    }

    /* the data made on this phone (ports/setup/core/rb.h) */
    static File data(Context c) {
        return new File(c.getFilesDir(), "data");
    }

    /* the build that converts the data; null: a build with the data in the package */
    static String stamp(Context c) {
        try (InputStream i = c.getAssets().open("stamp.txt")) {
            return line(i, "");
        } catch (IOException e) {
            return null;
        }
    }

    /* setup.txt is written last, so the rest is there with it */
    static boolean ready(Context c) {
        String s = stamp(c);
        if (s == null)
            return true;
        try (InputStream i = new FileInputStream(new File(data(c), "setup.txt"))) {
            return s.equals(line(i, "build="));
        } catch (IOException e) {
            return false;
        }
    }

    private static String line(InputStream i, String begins) throws IOException {
        BufferedReader r = new BufferedReader(new InputStreamReader(i, StandardCharsets.UTF_8));
        for (String l; (l = r.readLine()) != null; )
            if (l.startsWith(begins))
                return l.substring(begins.length()).trim();
        return "";
    }
}
