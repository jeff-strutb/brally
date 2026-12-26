package com.strutb.tgrally;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PointF;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.Choreographer;
import android.view.MotionEvent;
import android.view.View;

/**
 * The N64 pad from fingers on the screen, as the iPhone app has it (ios/Sources/TouchPad.swift,
 * which says more about each).
 *
 * In a race:
 *   the wheel  a finger on the right of the brake zone holds the accelerator for as long as it is
 *              on the glass; sideways it steers, full lock at 90 dp either side, the neutral point
 *              sliding along when it goes past the lock. A wheel is drawn where it landed.
 *   the brake  a finger on the left of the screen brakes and, once the car has stopped, reverses.
 * Elsewhere a tap or a swipe goes to the game's own targets. In the paint shop a finger is the
 * pointer, and a tap with two is B. The pause button opens the app's pause screen and shuts it, and
 * the back button goes back where there is something to go back to; anywhere a tap with two fingers
 * is the pause button, and a tap with three steps the sound's low-pass filter.
 */
@SuppressLint("ViewConstructor")
final class TouchView extends View implements Choreographer.FrameCallback {
    private static final float STEER_RANGE = 90;        /* dp of sideways travel to full lock */
    private static final float BRAKE_ZONE = 0.3f;       /* the left of the screen that brakes */
    private static final float WHEEL_SIZE = 160, WHEEL_DEGREES = 120;
    private static final float PEDAL_W = 84, PEDAL_H = 128, ICON_W = 60, ICON_H = 48;
    private static final long TAP_MS = 250, GESTURE_MS = 400, PAINT_MS = 60, NOTE_MS = 1600, NOTE_FADE_MS = 400;
    private static final float TAP_DP = 12, SWIPE_DP = 30;

    /* mux.h's RM_TOUCH_* */
    private static final int DRIVE = 1, BR = 2, POINTER = 4, PAUSED = 8, BACK = 16, PAUSE = 32;

    private enum Role { WHEEL, BRAKE, PAUSE, BACK, MENU, PAINT, NONE }

    private static final class Finger {
        Role role;
        float x, y;                                     /* where it landed */
        long began;
    }

    private final View game;                            /* what the games are drawn on: a tap's place is in it */
    private final float dp;
    private final SharedPreferences kept;
    private final SparseArray<Finger> fingers = new SparseArray<>();

    private int touching;                               /* GameActivity.touching: what a finger is now */
    private boolean gas, brake;
    private float steer;
    private final PointF wheel = new PointF();

    /* one gesture: from the first finger down to the last up */
    private long gestureBegan;
    private int gestureFingers;
    private boolean gestureMoved;

    /* the finger that is the paint shop's pointer: pressed (A) once it is held or moves */
    private Finger paint;
    private boolean paintPressed, paintTwo;
    private final PointF lastPaint = new PointF();

    private String note;
    private long noteBegan;

    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF box = new RectF();

    TouchView(Context context, View game) {
        super(context);
        this.game = game;
        dp = getResources().getDisplayMetrics().density;
        kept = ((GameActivity) context).getPreferences(Context.MODE_PRIVATE);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        fill.setTextAlign(Paint.Align.CENTER);
        fill.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        setFocusable(false);                            /* (keys and controllers are SDL's view's) */
        GameActivity.lowpass(filter());
    }

    private boolean driving() { return (touching & DRIVE) != 0; }
    private boolean painting() { return (touching & POINTER) != 0; }

    /* ---- each picture of the display's ---- */
    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        Choreographer.getInstance().postFrameCallback(this);
    }

    @Override
    protected void onDetachedFromWindow() {
        Choreographer.getInstance().removeFrameCallback(this);
        super.onDetachedFromWindow();
    }

    @Override
    public void doFrame(long at) {
        int now = GameActivity.touching(), was = touching;
        Choreographer.getInstance().postFrameCallback(this);
        touching = now;
        if (((now ^ was) & (BR | PAUSED)) != 0)         /* the other game or the pause screen is in front: */
                                                        /* the fingers are let go */
            reset();
        if (paint != null && !paintPressed && !paintTwo && SystemClock.uptimeMillis() - paint.began >= PAINT_MS)
            paintPress();
        if (now != was || note != null)
            invalidate();
    }

    /* ---- the fingers ---- */
    private boolean has(Role r) {
        for (int i = 0; i < fingers.size(); i++)
            if (fingers.valueAt(i).role == r)
                return true;
        return false;
    }

    private Role role(float x, float y) {
        if ((touching & PAUSE) != 0 && icon(false).contains(x, y))
            return Role.PAUSE;
        if ((touching & BACK) != 0 && icon(true).contains(x, y))
            return Role.BACK;
        if (driving()) {
            if (x < getWidth() * BRAKE_ZONE)
                return Role.BRAKE;
            return has(Role.WHEEL) ? Role.NONE : Role.WHEEL;
        }
        if (painting())
            return paint == null ? Role.PAINT : Role.NONE;
        return has(Role.MENU) ? Role.NONE : Role.MENU;
    }

    private float u(float x) { return game.getWidth() > 0 ? (x - game.getLeft()) / game.getWidth() : 0; }
    private float v(float y) { return game.getHeight() > 0 ? (y - game.getTop()) / game.getHeight() : 0; }

    private void pointer(float x, float y, int buttons) { GameActivity.pointer(u(x), v(y), buttons); }

    private void paintPress() {
        paintPressed = true;
        pointer(paint.x, paint.y, 1);
    }

    private void pad() {
        GameActivity.wheel(gas, steer, brake);
        invalidate();
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int i = e.getActionIndex();
        touching = GameActivity.touching();
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            requestUnbufferedDispatch(e);               /* as they come, not gathered up for the next picture */
            reset();
            /* fall through */
        case MotionEvent.ACTION_POINTER_DOWN:
            down(e.getPointerId(i), e.getX(i), e.getY(i));
            break;
        case MotionEvent.ACTION_MOVE:
            for (i = 0; i < e.getPointerCount(); i++)
                moved(e.getPointerId(i), e.getX(i), e.getY(i));
            break;
        case MotionEvent.ACTION_POINTER_UP:
        case MotionEvent.ACTION_UP:
            up(e.getPointerId(i), e.getX(i), e.getY(i));
            break;
        case MotionEvent.ACTION_CANCEL:
            reset();
            break;
        default:
            break;
        }
        return true;
    }

    private void down(int id, float x, float y) {
        Finger f = new Finger();
        f.x = x;
        f.y = y;
        f.began = SystemClock.uptimeMillis();
        if (fingers.size() == 0) {
            gestureBegan = f.began;
            gestureFingers = 0;
            gestureMoved = false;
            paintTwo = false;
        }
        gestureFingers++;
        f.role = role(x, y);
        fingers.put(id, f);
        switch (f.role) {
        case WHEEL:
            wheel.set(x, y);
            gas = true;
            steer = 0;
            pad();
            break;
        case BRAKE:
            brake = true;
            pad();
            break;
        case PAUSE:
        case BACK:
            invalidate();
            break;
        case PAINT:
            paint = f;
            paintPressed = false;
            paintTwo = false;
            lastPaint.set(x, y);
            break;
        case NONE:
            if (paint != null && !paintPressed)
                paintTwo = true;
            break;
        default:
            break;
        }
    }

    private void moved(int id, float x, float y) {
        Finger f = fingers.get(id);
        float far, raw, range = STEER_RANGE * dp;
        if (f == null)
            return;
        far = (float) Math.hypot(x - f.x, y - f.y);
        if (far > TAP_DP * dp)
            gestureMoved = true;
        if (f.role == Role.PAINT) {
            if (!paintPressed && !paintTwo && far > TAP_DP * dp / 2)
                paintPress();
            if (paintPressed)
                pointer(x, y, 1);
        } else if (f.role == Role.WHEEL) {
            raw = x - wheel.x;
            if (raw > range) {
                wheel.x = x - range;
                raw = range;
            } else if (raw < -range) {
                wheel.x = x + range;
                raw = -range;
            }
            if (steer != raw / range) {
                steer = raw / range;
                pad();
            }
        }
    }

    private void up(int id, float x, float y) {
        Finger f = fingers.get(id);
        long now = SystemClock.uptimeMillis();
        if (f == null)
            return;
        fingers.remove(id);
        switch (f.role) {
        case WHEEL:
            gas = false;
            steer = 0;
            pad();
            break;
        case BRAKE:
            brake = has(Role.BRAKE);
            pad();
            break;
        case PAUSE:
            if (icon(false).contains(x, y))
                GameActivity.pause();
            gestureMoved = true;                        /* (not a tap besides) */
            invalidate();
            break;
        case PAINT:
            paint = null;
            if (paintPressed) {
                pointer(x, y, 0);
            } else if (!paintTwo) {
                pointer(f.x, f.y, 1);                   /* a quick tap: a click there */
                pointer(f.x, f.y, 0);
            }
            paintPressed = false;
            break;
        case BACK:
            if (icon(true).contains(x, y))
                GameActivity.backButton();
            gestureMoved = true;
            invalidate();
            break;
        case MENU:
            if (gestureFingers == 1) {
                float dx = x - f.x, dy = y - f.y, far = (float) Math.hypot(dx, dy);
                if (far <= TAP_DP * dp && now - f.began <= TAP_MS)
                    GameActivity.tap(u(x), v(y));
                else if (far >= SWIPE_DP * dp)
                    GameActivity.swipe(dx / dp, dy / dp);
            }
            break;
        default:
            break;
        }
        if (fingers.size() == 0 && !gestureMoved && now - gestureBegan <= GESTURE_MS) {
            if (gestureFingers == 2 && paintTwo) {
                pointer(lastPaint.x, lastPaint.y, 2);   /* B where the first finger landed */
                pointer(lastPaint.x, lastPaint.y, 0);
            } else if (gestureFingers == 2) {
                GameActivity.pause();
            } else if (gestureFingers == 3) {
                nextFilter();
            }
        }
    }

    /* every finger let go (another game or another program is in front) */
    void reset() {
        if (paintPressed)
            pointer(lastPaint.x, lastPaint.y, 0);
        paint = null;
        paintPressed = false;
        paintTwo = false;
        fingers.clear();
        gas = false;
        brake = false;
        steer = 0;
        pad();
    }

    /* ---- the sound's low-pass filter: the games' mix carries a fizz above 8 kHz that the console's
     * own output and a television softened. The cut is kept between runs ---- */
    private static final int[] FILTERS = { 0, 8000, 7000, 6000, 5000 };     /* Hz; 0: off */

    private int filter() { return kept.getInt("audioLowpassHz", 5000); }

    private void nextFilter() {
        int at = 0, next;
        for (int i = 0; i < FILTERS.length; i++)
            if (FILTERS[i] == filter())
                at = i;
        next = FILTERS[(at + 1) % FILTERS.length];
        kept.edit().putInt("audioLowpassHz", next).apply();
        GameActivity.lowpass(next);
        note = next == 0 ? "Sound filter: off" : "Sound filter: " + next / 1000 + " kHz";
        noteBegan = SystemClock.uptimeMillis();
        invalidate();
    }

    /* ---- what is drawn ---- */
    /* where the pause button is, or the back button: pause at the top centre in a race, else in the
     * top right corner; back in the top left */
    private RectF icon(boolean back) {
        float x = back ? game.getLeft() + 40 * dp
                : driving() ? game.getLeft() + game.getWidth() / 2f : game.getRight() - 40 * dp, y = 30 * dp;
        box.set(x - ICON_W * dp / 2, y - ICON_H * dp / 2, x + ICON_W * dp / 2, y + ICON_H * dp / 2);
        return box;
    }

    @Override
    protected void onDraw(Canvas c) {
        super.onDraw(c);
        if (driving()) {
            drawPedal(c);
            if (gas)
                drawWheel(c);
        }
        if ((touching & PAUSE) != 0)
            drawPause(c);
        if ((touching & BACK) != 0)
            drawBack(c);
        drawNote(c);
    }

    private static int colour(int rgb, float alpha) { return rgb & 0xFFFFFF | Math.round(alpha * 255) << 24; }

    /* the brake pedal on the left: a ribbed pad, brighter while pressed */
    private void drawPedal(Canvas c) {
        float a = brake ? 0.85f : 0.4f, k = dp * (brake ? 0.94f : 1);
        c.save();
        c.translate(getWidth() * BRAKE_ZONE / 2, getHeight() * 0.62f);
        c.scale(k, k);
        c.translate(-PEDAL_W / 2, -PEDAL_H / 2);
        box.set(4, 4, PEDAL_W - 4, PEDAL_H - 4);
        fill.setColor(colour(0x141414, 0.55f * a));
        c.drawRoundRect(box, 16, 16, fill);
        line.setColor(colour(0xE84A3C, a));
        line.setStrokeWidth(4);
        c.drawRoundRect(box, 16, 16, line);
        line.setStrokeWidth(5);
        for (int i = 0; i < 4; i++)
            c.drawLine(22, 22 + i * 16, PEDAL_W - 22, 22 + i * 16, line);
        fill.setColor(colour(0xE84A3C, a));
        fill.setTextSize(13);
        c.drawText("BRAKE", PEDAL_W / 2, PEDAL_H - 20, fill);
        c.restore();
    }

    /* the back button: an arrow */
    private void drawBack(Canvas c) {
        float x, y;
        icon(true);
        x = box.centerX() - dp;
        y = box.centerY();
        for (int i = 0; i < 2; i++) {
            line.setColor(i == 0 ? colour(0, 0.3f) : colour(0xFFFFFF, has(Role.BACK) ? 1 : 0.75f));
            line.setStrokeWidth((i == 0 ? 8 : 6) * dp);
            box.set(x - 6 * dp, y - 12 * dp, x + 6 * dp, y + 12 * dp);
            c.drawLines(new float[] { box.right, box.top, box.left, y, box.left, y, box.right, box.bottom }, line);
        }
    }

    /* the pause button: two bars */
    private void drawPause(Canvas c) {
        float x, y;
        icon(false);
        x = box.centerX();
        y = box.centerY();
        for (int i = -1; i <= 1; i += 2) {
            box.set(x + (i * 7 - 4) * dp, y - 12 * dp, x + (i * 7 + 4) * dp, y + 12 * dp);
            line.setColor(colour(0, 0.3f));
            line.setStrokeWidth(1.5f * dp);
            c.drawRoundRect(box, 2 * dp, 2 * dp, line);
            fill.setColor(colour(0xFFFFFF, has(Role.PAUSE) ? 1 : 0.75f));
            c.drawRoundRect(box, 2 * dp, 2 * dp, fill);
        }
    }

    /* the steering wheel under the finger: a rim, a hub and three spokes, on a glow */
    private void drawWheel(Canvas c) {
        float k = WHEEL_SIZE * dp / 100;
        c.save();
        c.translate(wheel.x, wheel.y);
        c.rotate(steer * WHEEL_DEGREES);
        c.scale(k, k);
        line.setColor(colour(0xF5D34A, 0.15f));
        line.setStrokeWidth(15);
        c.drawCircle(0, 0, 44, line);
        line.setColor(colour(0xF5D34A, 0.9f));
        line.setStrokeWidth(9);
        c.drawCircle(0, 0, 44, line);
        line.setStrokeWidth(7);
        c.drawLine(0, -10, 0, -40, line);
        c.drawLine(9, 6, 34, 20, line);
        c.drawLine(-9, 6, -34, 20, line);
        fill.setColor(colour(0xF5D34A, 1));
        c.drawCircle(0, 0, 11, fill);
        c.restore();
    }

    /* a line of text at the top of the screen for a moment */
    private void drawNote(Canvas c) {
        long t = SystemClock.uptimeMillis() - noteBegan;
        float a = t <= NOTE_MS ? 1 : 1 - (t - NOTE_MS) / (float) NOTE_FADE_MS, x = getWidth() / 2f, y = 34 * dp, w;
        if (note == null)
            return;
        if (a <= 0) {
            note = null;
            return;
        }
        fill.setTextSize(15 * dp);
        w = fill.measureText(note) / 2 + 12 * dp;
        box.set(x - w, y - 14 * dp, x + w, y + 14 * dp);
        fill.setColor(colour(0, 0.6f * a));
        c.drawRoundRect(box, 8 * dp, 8 * dp, fill);
        fill.setColor(colour(0xFFFFFF, a));
        c.drawText(note, x, y + 5 * dp, fill);
    }
}
