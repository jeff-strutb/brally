package com.strutb.tgrally;

import android.content.Context;
import android.graphics.Insets;
import android.graphics.Rect;
import android.os.Build;
import android.view.DisplayCutout;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.WindowInsets;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLSurface;

import java.util.Collections;

/**
 * What the games are drawn on: SDL's view, with the window handed to host_android.c. It has the
 * whole height of the screen and stays clear of a camera at its sides, as on the iPhone.
 */
final class GameSurface extends SDLSurface {
    private final GameActivity activity;

    GameSurface(Context context) {
        super(context);
        activity = (GameActivity) context;
        setLayoutParams(new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.MATCH_PARENT, RelativeLayout.LayoutParams.MATCH_PARENT));
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        Surface s = holder.getSurface();
        /* (without this a game is held to 60 a second on some displays that can do more) */
        if (Build.VERSION.SDK_INT >= 30)
            s.setFrameRate(activity.fastest(), Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        GameActivity.window(s, width, height);
        super.surfaceChanged(holder, format, width, height);
    }

    /* the surface is gone once this has returned */
    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        GameActivity.window(null, 0, 0);
        super.surfaceDestroyed(holder);
    }

    @Override
    public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
        int left = 0, right = 0;
        if (Build.VERSION.SDK_INT >= 30) {
            Insets i = insets.getInsets(WindowInsets.Type.displayCutout());
            left = i.left;
            right = i.right;
        } else if (Build.VERSION.SDK_INT >= 28) {
            DisplayCutout c = insets.getDisplayCutout();
            if (c != null) {
                left = c.getSafeInsetLeft();
                right = c.getSafeInsetRight();
            }
        }
        RelativeLayout.LayoutParams p = (RelativeLayout.LayoutParams) getLayoutParams();
        if (p.leftMargin != left || p.rightMargin != right) {
            p.setMargins(left, 0, right, 0);
            setLayoutParams(p);
        }
        return super.onApplyWindowInsets(v, insets);
    }

    /* a thumb that begins at the screen's edge drives; it does not go Back. (With the bars hidden
     * the system grants that for the whole edge) */
    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        super.onLayout(changed, l, t, r, b);
        if (Build.VERSION.SDK_INT >= 29)
            setSystemGestureExclusionRects(Collections.singletonList(new Rect(0, 0, r - l, b - t)));
    }

    /* the fingers are TouchView's, above this one */
    @Override
    public boolean onTouch(View v, MotionEvent e) {
        return false;
    }

    /* SDL's joystick made of how the phone is held: the games have no use for it */
    @Override
    protected void enableSensor(int type, boolean on) {
    }
}
