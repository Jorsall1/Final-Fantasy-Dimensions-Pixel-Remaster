// GameSurface.java -- SDL's drawing surface at the display's real pixels.
//
// This software may be modified and distributed under the terms of the MIT license.
package com.ffd.pixelremaster;

import android.content.Context;
import android.graphics.Point;
import android.view.Display;
import android.view.SurfaceHolder;

import org.libsdl.app.SDLSurface;

final class GameSurface extends SDLSurface {
    /** Tests (a debuggable build): the surface at this many percent of its size, the canary of the sharpness check. */
    static int percent = 100;

    private final GameActivity activity;
    int surfaceWidth = 0, surfaceHeight = 0;
    private int fixedWidth = 0, fixedHeight = 0;

    GameSurface(Context c) {
        super(c);
        activity = (GameActivity) c;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldWidth, int oldHeight) {
        super.onSizeChanged(w, h, oldWidth, oldHeight);
        realPixels();
    }

    /** Where the system draws the whole screen smaller and enlarges it (a lower resolution chosen in Android's settings on some phones), the
     *  game's surface still gets the panel's own pixels. In every other case the surface is as large as the view. */
    void realPixels() {
        final int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        final Display d = activity.getWindowManager().getDefaultDisplay();
        final Display.Mode m = d.getMode();
        final Point logical = new Point();
        d.getRealSize(logical);
        final int panelLong = Math.max(m.getPhysicalWidth(), m.getPhysicalHeight()), panelShort = Math.min(m.getPhysicalWidth(), m.getPhysicalHeight());
        int fw = 0, fh = 0;
        final boolean whole = w == logical.x && h == logical.y;
        if (whole && (Math.max(w, h) != panelLong || Math.min(w, h) != panelShort)
                && Math.abs((double) Math.max(w, h) / Math.min(w, h) * panelShort / panelLong - 1.0) < 0.01) {
            fw = w >= h ? panelLong : panelShort;
            fh = w >= h ? panelShort : panelLong;
        }
        if (percent != 100) {
            fw = w * percent / 100;
            fh = h * percent / 100;
        }
        if (fw == fixedWidth && fh == fixedHeight) return;
        fixedWidth = fw;
        fixedHeight = fh;
        if (fw > 0) getHolder().setFixedSize(fw, fh);
        else getHolder().setSizeFromLayout();
    }

    /** SDL takes the focus at every resume: not from the page before the game (SaveAccess). */
    @Override
    public boolean requestFocus(int direction, android.graphics.Rect from) {
        return (activity == null || !activity.pageShown()) && super.requestFocus(direction, from);
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        surfaceWidth = width;
        surfaceHeight = height;
        super.surfaceChanged(holder, format, width, height);
        activity.screenChanged();
    }
}
