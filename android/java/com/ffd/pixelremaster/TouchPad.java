// TouchPad.java -- the on-screen controller: every button of an Xbox pad, sent to the game as a real pad's (bridge_android.cpp nativeTouch),
// so the button names on the help pages, the remap page, L+R and the name page need nothing of their own.
// It is there while no real pad is connected and Settings, Controls, Touch buttons is on Auto. Its places, sizes, opacity and vibration are the player's
// (config.ini touch_*; the editor: game/config_screen.cpp TickTouch, here command()). After an idea and a first version by Luccax.
//
// This software may be modified and distributed under the terms of the MIT license.
package com.ffd.pixelremaster;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Toast;

import java.util.Collections;
import java.util.Locale;

final class TouchPad extends View {
    // SDL's button numbers; 100 / 101: the triggers
    private static final int UP = 11, DOWN = 12, LEFT = 13, RIGHT = 14;
    private static final String[] NAMES = {"A", "B", "X", "Y", "LT", "LB", "RT", "RB", "Back", "Start"};
    private static final int[] SOURCES = {0, 1, 2, 3, 100, 9, 101, 10, 4, 6};
    private static final int FACES = 4;  // (the first four are round)

    /** Per button the number of the one whose letter it shows: the letters move with their jobs when the player remaps them. */
    static volatile String names = "";

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF[] at = new RectF[NAMES.length];
    private final Path cross = new Path();
    private float padX, padY, padR;          // the D-pad's middle and half its size
    private int left, top, right, bottom;    // what cutouts and round corners take, in this view's pixels
    private int crossPointer = -1, way = 0;  // the finger on the D-pad and the direction it holds (0: none)
    private long down = 0;                   // one bit per button of NAMES
    private boolean shown;
    private boolean pad, off, vibration = true, editing;
    private float strength = 60 / 70f;       // (1: as strong as the first version's)
    private String hint = "";
    /** The player's own places and sizes: "button:dx,dy,step;..." (dx, dy: 1/10000 of the view's width and height; CROSS the D-pad). */
    static volatile String layout = "";
    private static final int CROSS = NAMES.length, STEP = 4;  // (size 1 .. 10; 4: as made)
    private final float[] moveX = new float[CROSS + 1], moveY = new float[CROSS + 1];
    private final int[] step = new int[CROSS + 1];
    private int picked = -1;                 // the editor's button
    private float grabX, grabY;
    private boolean tapping;
    private final Runnable back = () -> {
        if (off && !pad) {
            GameActivity.nativeTouchOn();
            tick();
        }
    };

    TouchPad(Context c, boolean pad) {
        super(c);
        this.pad = pad;
        java.util.Arrays.fill(step, STEP);
        for (int i = 0; i < at.length; ++i) at[i] = new RectF();
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(Typeface.DEFAULT_BOLD);
        shown = !pad;
    }

    void insets(int l, int t, int r, int b, int corner) {
        final int c = Math.round(corner * .3f);  // (a round corner takes about this much of a square one)
        l = Math.max(l, c);
        t = Math.max(t, c);
        r = Math.max(r, c);
        b = Math.max(b, c);
        if (l == left && t == top && r == right && b == bottom) return;
        left = l;
        top = t;
        right = r;
        bottom = b;
        place();
    }

    /** A real pad is connected (hide), or the last one is gone (show). */
    void pads(boolean any) {
        pad = any;
        show();
    }

    void rows(boolean off, int opacity, boolean vibration, String layout, String hint) {
        this.off = off;
        this.strength = opacity / 70f;
        this.vibration = vibration;
        this.hint = hint;
        if (!editing && !layout.equals(TouchPad.layout)) read(layout);
        show();
        invalidate();
    }

    /** The editor: 0 / 1 off / on, 2 / 3 the picked button smaller / larger, 4 everything as made. */
    void command(int what) {
        if (what <= 1) {
            letGo();
            if (tapping) ((GameActivity) getContext()).touchTap(0, 0, false);  // (Done: the finger is still down when the editor closes)
            tapping = false;
            editing = what == 1;
            pick(-1);
            show();
        } else if (what == 4) {
            read("");
            pick(-1);
        } else if (picked >= 0) {
            step[picked] = Math.max(1, Math.min(10, step[picked] + (what == 3 ? 1 : -1)));
            write();
            pick(picked);
        }
        place();
    }

    private void pick(int i) {
        picked = i;
        GameActivity.nativeTouchPicked(i, i < 0 ? STEP : step[i]);
        invalidate();
    }

    private void read(String s) {
        java.util.Arrays.fill(moveX, 0f);
        java.util.Arrays.fill(moveY, 0f);
        java.util.Arrays.fill(step, STEP);
        for (String one : s.split(";")) {
            final String[] p = one.split("[:,]");
            if (p.length != 4) continue;
            try {
                final int i = Integer.parseInt(p[0].trim());
                if (i < 0 || i > CROSS) continue;
                moveX[i] = Math.max(-10000, Math.min(10000, Integer.parseInt(p[1].trim()))) / 10000f;
                moveY[i] = Math.max(-10000, Math.min(10000, Integer.parseInt(p[2].trim()))) / 10000f;
                step[i] = Math.max(1, Math.min(10, Integer.parseInt(p[3].trim())));
            } catch (NumberFormatException e) {
                // (a broken file: that button as made)
            }
        }
        write();
        place();
    }

    private void write() {
        final StringBuilder b = new StringBuilder();
        for (int i = 0; i <= CROSS; ++i) {
            final int x = Math.round(moveX[i] * 10000), y = Math.round(moveY[i] * 10000);
            if (x != 0 || y != 0 || step[i] != STEP) b.append(String.format(Locale.ROOT, "%d:%d,%d,%d;", i, x, y, step[i]));
        }
        layout = b.toString();
    }

    private void show() {
        final boolean on = editing || (!pad && !off);
        if (on == shown) return;
        if (!on) letGo();
        shown = on;
        GameActivity.nativeLog("touch pad: " + (on ? "shown" : "hidden"));
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        place();
    }

    private void place() {
        final int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (!editing) letGo();
        // Sizes for thumbs: a phone's height, on a tablet no larger. All of it stays above the battle's windows
        // (names, HP, gauges: from 0.68 of the height) and below its help line.
        final float u = Math.min(Math.min(h, w * .56f), 430 * getResources().getDisplayMetrics().density);
        final float gap = .035f * u, l = left + gap, r = w - right - gap, b = h - bottom - gap;
        padR = .2f * u;
        padX = l + padR;
        padY = Math.min(b, .665f * h) - padR;
        final float[] made = {padX, padY, padR};  // (the others' places hang on the D-pad's as made)
        padR *= size(CROSS);
        padX = keep(padX + moveX[CROSS] * w, padR, left, w - right);
        padY = keep(padY + moveY[CROSS] * h, padR, top, h - bottom);
        final float a = padR * .36f;
        cross.reset();
        cross.addRoundRect(new RectF(padX - a, padY - padR, padX + a, padY + padR), a * .4f, a * .4f, Path.Direction.CW);
        final Path flat = new Path();
        flat.addRoundRect(new RectF(padX - padR, padY - a, padX + padR, padY + a), a * .4f, a * .4f, Path.Direction.CW);
        cross.op(flat, Path.Op.UNION);

        final float fr = .078f * u, d = .128f * u, fx = r - d - fr, fy = made[1];
        round(0, fx, fy + d, fr);
        round(1, fx + d, fy, fr);
        round(2, fx - d, fy, fr);
        round(3, fx, fy - d, fr);
        final float sw = .17f * u, sh = .1f * u, t = Math.max(top + 1.2f * gap + .075f * u, made[1] - made[2] - .045f * u - sh);
        at[4].set(l, t, l + sw, t + sh);
        at[5].set(l + sw + gap, t, l + 2 * sw + gap, t + sh);
        at[6].set(r - sw, t, r, t + sh);
        at[7].set(r - 2 * sw - gap, t, r - sw - gap, t + sh);
        // Back and Start: smaller, over the shoulder buttons at the outer edges, off the menus' windows
        final float bw = .15f * u, bh = .075f * u, bt = Math.max(top, t - gap - bh);
        at[8].set(l, bt, l + bw, bt + bh);
        at[9].set(r - bw, bt, r, bt + bh);
        for (int i = 0; i < at.length; ++i) {
            final float hw = at[i].width() / 2f * size(i), hh = at[i].height() / 2f * size(i);
            final float x = keep(at[i].centerX() + moveX[i] * w, hw, left, w - right), y = keep(at[i].centerY() + moveY[i] * h, hh, top, h - bottom);
            at[i].set(x - hw, y - hh, x + hw, y + hh);
        }
        if ((getContext().getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0) {  // (for android/touch.py)
            final StringBuilder all = new StringBuilder("touch places: cross " + (int) padX + " " + (int) padY + " " + (int) padR);
            for (int i = 0; i < at.length; ++i) all.append(", ").append(NAMES[i]).append(' ').append((int) at[i].centerX()).append(' ').append((int) at[i].centerY());
            GameActivity.nativeLog(all.toString());
        }
        if (Build.VERSION.SDK_INT >= 29)  // (a thumb sliding on the D-pad is not Android's Back swipe)
            setSystemGestureExclusionRects(Collections.singletonList(new Rect(0, (int) (padY - padR), (int) (padX + padR), (int) (padY + padR))));
        invalidate();
    }

    private float size(int i) {
        return .6f + .1f * step[i];
    }

    /** Never off the screen. */
    private static float keep(float v, float half, float lo, float hi) {
        return hi - lo < 2 * half ? (lo + hi) / 2f : Math.max(lo + half, Math.min(hi - half, v));
    }

    private void round(int i, float x, float y, float r) {
        at[i].set(x - r, y - r, x + r, y + r);
    }

    @Override
    protected void onDraw(Canvas c) {
        if (!shown) return;
        final float line = Math.max(2f, getHeight() * .005f);
        paint.setStrokeWidth(line);
        fill(editing && picked == CROSS ? 0x50f8f800 : 0x50000000);
        c.drawPath(cross, paint);
        edge(CROSS);
        c.drawPath(cross, paint);
        for (int k = UP; k <= RIGHT; ++k) {
            final float dx = k == LEFT ? -1 : k == RIGHT ? 1 : 0, dy = k == UP ? -1 : k == DOWN ? 1 : 0;
            final float x = padX + dx * padR * .68f, y = padY + dy * padR * .68f, s = padR * .15f;
            final Path p = new Path();
            p.moveTo(x + dx * s, y + dy * s);
            p.lineTo(x - dx * s + dy * s, y - dy * s + dx * s);
            p.lineTo(x - dx * s - dy * s, y - dy * s - dx * s);
            p.close();
            fill(way == k ? 0xffffffff : 0xa0ffffff);
            c.drawPath(p, paint);
        }
        for (int i = 0; i < at.length; ++i) {
            final boolean on = (down >> i & 1) != 0;
            final float r = at[i].height() / (i < FACES ? 2f : 2.6f);
            fill(on ? 0xa0ffffff : editing && picked == i ? 0x50f8f800 : 0x50000000);
            c.drawRoundRect(at[i], r, r, paint);
            edge(i);
            c.drawRoundRect(at[i], r, r, paint);
            fill(on ? 0xff000000 : editing && picked == i ? 0xfff8f800 : 0xd0ffffff);
            final String shows = names;
            final int k = shows.length() == NAMES.length ? shows.charAt(i) - '0' : i;
            final String name = NAMES[k >= 0 && k < NAMES.length ? k : i];
            paint.setTextSize(at[i].height() * (i >= FACES ? .48f : name.length() > 2 ? .28f : name.length() > 1 ? .4f : .5f));
            c.drawText(name, at[i].centerX(), at[i].centerY() - (paint.ascent() + paint.descent()) / 2f, paint);
        }
    }

    private void fill(int colour) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(faint(colour));
    }

    private void edge(int i) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(editing && picked == i ? 0xfff8f800 : faint(0x90ffffff));
    }

    private int faint(int colour) {
        return Math.min(255, Math.round((colour >>> 24) * strength)) << 24 | colour & 0xffffff;
    }

    /** The editor: a finger on a button picks and drags it; anywhere else it is the game's (the editor's window). */
    private void edit(MotionEvent e) {
        final float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                int i = nearest(x, y);
                if (i < 0 && Math.max(Math.abs(x - padX), Math.abs(y - padY)) <= padR) i = CROSS;
                tapping = i < 0;
                if (tapping) {
                    ((GameActivity) getContext()).touchTap(x, y, true);
                    return;
                }
                pick(i);
                grabX = x - (i == CROSS ? padX : at[i].centerX());
                grabY = y - (i == CROSS ? padY : at[i].centerY());
                break;
            case MotionEvent.ACTION_MOVE:
                if (tapping || picked < 0) return;
                final int k = picked;
                final float cx = k == CROSS ? padX : at[k].centerX(), cy = k == CROSS ? padY : at[k].centerY();
                moveX[k] += (x - grabX - cx) / getWidth();
                moveY[k] += (y - grabY - cy) / getHeight();
                place();
                // (held at the screen's edge: the place it really has)
                moveX[k] -= (x - grabX - (k == CROSS ? padX : at[k].centerX())) / getWidth();
                moveY[k] -= (y - grabY - (k == CROSS ? padY : at[k].centerY())) / getHeight();
                write();
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (tapping) ((GameActivity) getContext()).touchTap(x, y, false);
                tapping = false;
                break;
            default:
                break;
        }
    }

    private void tick() {
        try {
            final Vibrator v = (Vibrator) getContext().getSystemService(Context.VIBRATOR_SERVICE);
            if (v == null || !v.hasVibrator()) return;
            v.vibrate(Build.VERSION.SDK_INT >= 29 ? VibrationEffect.createPredefined(VibrationEffect.EFFECT_TICK) : VibrationEffect.createOneShot(12, 80));
        } catch (RuntimeException e) {
            vibration = false;  // (a device that refuses: never again in this run)
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        final int action = e.getActionMasked(), index = e.getActionIndex();
        if (editing) {
            edit(e);
            return true;
        }
        if (!shown) {
            if (pad || !off) return false;
            if (action == MotionEvent.ACTION_DOWN) postDelayed(back, 2000);
            else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                removeCallbacks(back);
                if (off && e.getEventTime() - e.getDownTime() < 1000) Toast.makeText(getContext(), hint, Toast.LENGTH_LONG).show();
            }
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
            letGo();
            return true;
        }
        final boolean lifted = action == MotionEvent.ACTION_POINTER_UP, came = action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN;
        // The D-pad keeps its finger until that is lifted, also when it slides outside.
        if (lifted && e.getPointerId(index) == crossPointer) crossPointer = -1;
        if (came && crossPointer < 0 && Math.max(Math.abs(e.getX(index) - padX), Math.abs(e.getY(index) - padY)) <= padR * 1.2f)
            crossPointer = e.getPointerId(index);
        int now = 0;
        long keys = 0;
        for (int p = 0; p < e.getPointerCount(); ++p) {
            if (lifted && p == index) continue;
            final float x = e.getX(p), y = e.getY(p);
            if (e.getPointerId(p) == crossPointer) now = direction(x - padX, y - padY);
            else {
                final int i = nearest(x, y);
                if (i >= 0) keys |= 1L << i;
            }
        }
        set(now, keys);
        return true;
    }

    /** One of four (two at once would move a menu's hand twice); the one held stays until the finger is clearly nearer to another. */
    private int direction(float dx, float dy) {
        final float x = Math.abs(dx), y = Math.abs(dy);
        if (Math.max(x, y) < padR * .18f) return 0;
        final boolean held = way != 0, flat = way == LEFT || way == RIGHT;
        final boolean side = held ? (flat ? x * 1.25f >= y : x > y * 1.25f) : x > y;
        return side ? (dx < 0 ? LEFT : RIGHT) : (dy < 0 ? UP : DOWN);
    }

    /** The button under a finger, a little larger than drawn (-1: none). */
    private int nearest(float x, float y) {
        int best = -1;
        float far = padR * .12f;
        for (int i = 0; i < at.length; ++i) {
            final float dx = Math.max(0, Math.max(at[i].left - x, x - at[i].right)), dy = Math.max(0, Math.max(at[i].top - y, y - at[i].bottom));
            final float d = i < FACES ? (float) Math.hypot(x - at[i].centerX(), y - at[i].centerY()) - at[i].width() / 2f : (float) Math.hypot(dx, dy);
            if (d < far) {
                far = d;
                best = i;
            }
        }
        return best;
    }

    private void set(int newWay, long keys) {
        if (newWay == way && keys == down) return;
        if (vibration && ((keys & ~down) != 0 || newWay != 0 && newWay != way)) tick();
        if (newWay != way) {
            if (way != 0) GameActivity.nativeTouch(way, false);
            if (newWay != 0) GameActivity.nativeTouch(newWay, true);
            way = newWay;
        }
        for (int i = 0; i < NAMES.length; ++i)
            if (((keys ^ down) >> i & 1) != 0) GameActivity.nativeTouch(SOURCES[i], (keys >> i & 1) != 0);
        down = keys;
        invalidate();
    }

    private void letGo() {
        crossPointer = -1;
        set(0, 0);
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus) letGo();
    }
}
