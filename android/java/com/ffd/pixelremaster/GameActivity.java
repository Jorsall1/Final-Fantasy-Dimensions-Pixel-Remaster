// GameActivity.java -- the Android version's only activity: SDL's own (org.libsdl.app.SDLActivity) with the game's folders, the real
// full screen, the screen's rate, pads and calls. The native end: src/platform/bridge_android.cpp.
//
// This software may be modified and distributed under the terms of the MIT license.
package com.ffd.pixelremaster;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.hardware.display.DisplayManager;
import android.hardware.input.InputManager;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.RoundedCorner;
import android.view.Surface;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.GamePads;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;
import org.libsdl.app.SDLSurface;

import java.io.File;

public class GameActivity extends SDLActivity implements DisplayManager.DisplayListener, InputManager.InputDeviceListener {
    static native void nativeSetup();
    static native void nativeRefresh(float hz);
    static native void nativeInsets(int left, int top, int right, int bottom, int corner);
    static native void nativeCall(boolean on);
    static native void nativePadsChanged();
    static native void nativeLog(String line);
    static native void nativeTouch(int source, boolean down);
    static native void nativeTouchPicked(int button, int step);
    static native void nativeTouchTap(int x, int y, boolean down);
    static native void nativeTouchOn();

    private static GameActivity self;
    private static volatile int cap = 60;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private String[] arguments = new String[0];
    private GameSurface surface;
    private TouchPad touch;
    private final java.util.HashMap<String, String> said = new java.util.HashMap<>();
    private float askedRate = -1f;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    @Override
    protected SDLSurface createSDLSurface(Context c) {
        surface = new GameSurface(c);
        return surface;
    }

    @Override
    protected void onCreate(Bundle state) {
        self = this;
        GamePads.install();
        readTests();
        super.onCreate(state);  // (loads the libraries; the game itself starts later, with the first surface)
        if (mBrokenLibraries) return;
        nativeSetup();
        // The native side reads these (src/platform/assets_android.cpp, platform_sdl.cpp GetSaveDir, main.cpp's log).
        final File home = getFilesDir();
        env("FFD_APK", getApplicationInfo().sourceDir);
        env("FFD_HOME", home.getPath());
        env("FFD_SAVE_DIR", new File(home, "save").getPath());
        boolean ownSaves = false;  // (a test with a save folder of its own)
        for (String s : testEnv) {
            env(s.substring(0, s.indexOf('=')), s.substring(s.indexOf('=') + 1));
            ownSaves |= s.startsWith("FFD_SAVE_DIR=");
        }

        if (Build.VERSION.SDK_INT >= 30) {  // (28 / 29: the style's shortEdges)
            final WindowManager.LayoutParams p = getWindow().getAttributes();
            p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            getWindow().setAttributes(p);
        }
        getWindow().getDecorView().setOnApplyWindowInsetsListener((v, insets) -> {
            tellInsets(insets);
            return v.onApplyWindowInsets(insets);
        });
        ((DisplayManager) getSystemService(DISPLAY_SERVICE)).registerDisplayListener(this, handler);
        ((InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(this, handler);

        access = new SaveAccess(this, new File(home, "save"), this::savesReady);
        if (ownSaves) {
            ready.countDown();
            addTouchPad();
        } else access.start(mLayout);
    }

    // The game's thread waits in getArguments until it is known where the saves are.
    private final java.util.concurrent.CountDownLatch ready = new java.util.concurrent.CountDownLatch(1);
    private SaveAccess access;

    boolean pageShown() {
        return ready != null && ready.getCount() != 0;
    }

    private void savesReady() {
        if (SaveAccess.allowed(this)) env("FFD_SAVE_FOLDER", SaveAccess.folder().getPath());
        ready.countDown();
        addTouchPad();
        if (surface != null) surface.requestFocus();
    }

    private static volatile boolean rowOff, rowVibration = true;
    private static volatile int rowOpacity = 60;
    private static volatile String rowLayout = "", rowHint = "";

    /** From the game's thread: the settings of the on-screen buttons. */
    static void touchRows(boolean off, int opacity, boolean vibration, String layout, String hint) {
        rowOff = off;
        rowOpacity = opacity;
        rowVibration = vibration;
        rowLayout = layout;
        rowHint = hint;
        final GameActivity a = self;
        if (a != null) a.runOnUiThread(() -> {
            if (a.touch != null) a.touch.rows(off, opacity, vibration, layout, hint);
        });
    }

    /** From the game's thread: the editor (bridge_android.h TouchCommand). */
    static void touchCommand(int what) {
        final GameActivity a = self;
        if (a != null) a.runOnUiThread(() -> {
            if (a.touch != null) a.touch.command(what);
        });
    }

    static String touchLayout() {
        return TouchPad.layout;
    }

    /** A place of the view on the drawing surface. */
    void touchTap(float x, float y, boolean down) {
        final double k = surface != null && surface.getWidth() > 0 && surface.surfaceWidth > 0 ? (double) surface.surfaceWidth / surface.getWidth() : 1.0;
        nativeTouchTap((int) Math.round(x * k), (int) Math.round(y * k), down);
    }

    /** From the game's thread: the letter each on-screen button shows (its place's job after a remap). */
    static void touchNames(String names) {
        TouchPad.names = names;
        final GameActivity a = self;
        if (a != null && a.touch != null) a.touch.postInvalidate();
    }

    private void addTouchPad() {
        if (touch != null) return;
        touch = new TouchPad(this, GamePads.any());
        touch.rows(rowOff, rowOpacity, rowVibration, rowLayout, rowHint);
        mLayout.addView(touch, new android.view.ViewGroup.LayoutParams(-1, -1));
        if (lastInsets != null) tellInsets(lastInsets);
    }

    /** The on-screen buttons are there exactly while no real pad is connected (user 2026-12-23). */
    private void padsChanged() {
        nativePadsChanged();
        if (touch != null) touch.pads(GamePads.any());
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] names, int[] results) {
        if (request == SaveAccess.REQUEST) access.answered();
        else super.onRequestPermissionsResult(request, names, results);
    }

    // Tests only, in a debuggable build only: the PC version's command line and FFD_* switches (android/emu.py).
    private final java.util.ArrayList<String> testEnv = new java.util.ArrayList<>();

    private void readTests() {
        final Intent i = getIntent();
        if (i == null || (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0) return;
        final String args = i.getStringExtra("args");
        if (args != null && !args.isEmpty()) arguments = args.split(" ");
        final String sets = i.getStringExtra("env");
        if (sets != null)
            for (String s : sets.split(" "))
                if (s.startsWith("FFD_") && s.indexOf('=') > 0) testEnv.add(s);
        GameSurface.percent = i.getIntExtra("surface", 100);
    }

    @Override
    protected String[] getArguments() {
        try {
            ready.await();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return arguments;
    }

    /** Android's Back never leaves the game (Home and the task switcher do). */
    @Override
    public void onBackPressed() {
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (mBrokenLibraries) return;
        padsChanged();  // (a pad that slept with the screen)
        watchCalls.run();
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(watchCalls);
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) hideBars();
    }

    /** The game's native state lives as long as the process: a new start gets a new one. */
    @Override
    protected void onDestroy() {
        if (ready.getCount() != 0) Process.killProcess(Process.myPid());  // (closed on the page: the game never began)
        super.onDestroy();
        Process.killProcess(Process.myPid());
    }

    // --- the screen ---------------------------------------------------------------------------------------------------------------

    /** Real full screen: both bars gone; a swipe shows them for a moment, then they go by themselves. */
    private void hideBars() {
        if (Build.VERSION.SDK_INT < 30) return;  // (SDL's immersive flags)
        final WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        c.hide(WindowInsets.Type.systemBars());
    }

    private WindowInsets lastInsets;

    private void tellInsets(WindowInsets in) {
        lastInsets = in;
        int l = 0, t = 0, r = 0, b = 0, corner = 0;
        if (Build.VERSION.SDK_INT >= 28 && in != null) {
            final DisplayCutout c = in.getDisplayCutout();
            if (c != null) {
                l = c.getSafeInsetLeft();
                t = c.getSafeInsetTop();
                r = c.getSafeInsetRight();
                b = c.getSafeInsetBottom();
            }
        }
        if (Build.VERSION.SDK_INT >= 31 && in != null)
            for (int k = RoundedCorner.POSITION_TOP_LEFT; k <= RoundedCorner.POSITION_BOTTOM_LEFT; ++k) {
                final RoundedCorner q = in.getRoundedCorner(k);
                if (q != null) corner = Math.max(corner, q.getRadius());
            }
        if (touch != null) touch.insets(l, t, r, b, corner);
        final double k = surface != null && surface.getWidth() > 0 && surface.surfaceWidth > 0 ? (double) surface.surfaceWidth / surface.getWidth() : 1.0;
        nativeInsets((int) Math.ceil(l * k), (int) Math.ceil(t * k), (int) Math.ceil(r * k), (int) Math.ceil(b * k), (int) Math.ceil(corner * k));
        say("insets " + l + " " + t + " " + r + " " + b + ", corners " + corner);
    }

    /** The surface or the display changed: the rate and the cutouts to the native side, one log line of the sizes. */
    void screenChanged() {
        if (mBrokenLibraries || surface == null) return;
        final Display d = getWindowManager().getDefaultDisplay();
        final Display.Mode m = d.getMode();
        nativeRefresh(d.getRefreshRate());
        askRate();
        final WindowInsets in = getWindow().getDecorView().getRootWindowInsets();
        tellInsets(in != null ? in : lastInsets);
        say("surface " + surface.surfaceWidth + "x" + surface.surfaceHeight + ", display " + m.getPhysicalWidth() + "x" + m.getPhysicalHeight()
                + ", " + d.getRefreshRate() + " Hz");
    }

    private void say(String line) {
        final String kind = line.substring(0, line.indexOf(' '));
        if (line.equals(said.put(kind, line))) return;  // (each kind of line when it changes)
        nativeLog("screen: " + line);
    }

    /** From the game's thread: the FPS Cap (0: uncapped). */
    static void wantRate(int pictures) {
        cap = pictures;
        final GameActivity a = self;
        if (a != null) a.runOnUiThread(a::askRate);
    }

    // The display mode of the same size whose rate suits the cap, and the same said for the surface.
    private void askRate() {
        final Display d = getWindowManager().getDefaultDisplay();
        final Display.Mode now = d.getMode();
        final java.util.ArrayList<Display.Mode> same = new java.util.ArrayList<>();
        for (Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()) same.add(m);
        final float[] rates = new float[same.size()];
        for (int i = 0; i < rates.length; ++i) rates[i] = same.get(i).getRefreshRate();
        final int at = RatePick.pick(rates, cap);
        if (at < 0) return;
        final WindowManager.LayoutParams p = getWindow().getAttributes();
        if (p.preferredDisplayModeId != same.get(at).getModeId()) {
            p.preferredDisplayModeId = same.get(at).getModeId();
            getWindow().setAttributes(p);
        }
        final Surface s = surface.getHolder().getSurface();
        if (Build.VERSION.SDK_INT >= 30 && s != null && s.isValid()) s.setFrameRate(rates[at], Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        if (askedRate != rates[at]) {
            askedRate = rates[at];
            final StringBuilder all = new StringBuilder();
            for (float r : rates) all.append(' ').append(r);
            say("fps cap " + cap + ": asked for " + rates[at] + " Hz of" + all);
        }
    }

    @Override
    public void onDisplayAdded(int id) {
    }

    @Override
    public void onDisplayRemoved(int id) {
    }

    @Override
    public void onDisplayChanged(int id) {
        if (surface == null) return;
        surface.realPixels();
        screenChanged();
    }

    // --- pads and calls -----------------------------------------------------------------------------------------------------------

    /** From the game's thread, SDL's own for its pad list. */
    static void pollPads() {
        SDLControllerManager.pollInputDevices();
    }

    static void padOpened(int index) {
        GamePads.rest(index);
    }

    @Override
    public void onInputDeviceAdded(int id) {
        padsChanged();
    }

    @Override
    public void onInputDeviceRemoved(int id) {
        padsChanged();
    }

    @Override
    public void onInputDeviceChanged(int id) {
        padsChanged();
    }

    // (a phone call, not a voice chat beside the game; no permission needed)
    private final Runnable watchCalls = new Runnable() {
        @Override
        public void run() {
            handler.removeCallbacks(this);
            final int mode = ((AudioManager) getSystemService(AUDIO_SERVICE)).getMode();
            nativeCall(mode == AudioManager.MODE_RINGTONE || mode == AudioManager.MODE_IN_CALL);
            handler.postDelayed(this, 500);
        }
    };

    /** Through the native library: under arm64 translation (emulators) Java's own environment is not the game's. */
    private static void env(String name, String value) {
        nativeSetenv(name, value);
    }
}
