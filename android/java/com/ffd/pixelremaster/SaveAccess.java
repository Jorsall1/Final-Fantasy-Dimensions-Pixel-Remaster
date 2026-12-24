// SaveAccess.java -- the folder in shared storage that keeps the saves when the app is deleted, and the one page that asks Android for it.
// The files themselves: src/platform/saves_android.cpp.
//
// This software may be modified and distributed under the terms of the MIT license.
package com.ffd.pixelremaster;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.util.Locale;

final class SaveAccess {
    static final int REQUEST = 0x5a7e;
    private static final int BLUE = 0xff10206a;

    private final Activity activity;
    private final File saves;       // the app's own save folder (config.ini: the game's language)
    private final Runnable done;    // the game may start
    private final Handler handler = new Handler(Looper.getMainLooper());
    private LinearLayout page;
    private boolean inSettings = false, refused = false;

    SaveAccess(Activity a, File ownSaves, Runnable whenDone) {
        activity = a;
        saves = ownSaves;
        done = whenDone;
    }

    static File folder() {
        return new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), "FFD Pixel Remaster");
    }

    static boolean allowed(Context c) {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return c.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    /** With access: the game starts at once. Without: the page first, over the black surface. */
    void start(ViewGroup over) {
        if (allowed(activity)) {
            done.run();
            return;
        }
        final SharedPreferences seen = activity.getSharedPreferences("access", Context.MODE_PRIVATE);
        final boolean again = seen.getBoolean("asked", false);
        seen.edit().putBoolean("asked", true).apply();
        build(over, again);
    }

    // The page's language: the game's own when one was chosen, else the device's.
    private Context texts() {
        Locale l = null;
        try (BufferedReader r = new BufferedReader(new FileReader(new File(saves, "config.ini")))) {
            for (String s = r.readLine(); s != null; s = r.readLine()) {
                if (!s.startsWith("language")) continue;
                switch (s.substring(s.indexOf('=') + 1).trim()) {
                    case "japanese": l = Locale.JAPAN; break;
                    case "french": l = Locale.FRANCE; break;
                    case "spanish": l = new Locale("es", "ES"); break;
                    case "simplified_chinese": l = Locale.SIMPLIFIED_CHINESE; break;
                    case "traditional_chinese": l = Locale.TRADITIONAL_CHINESE; break;
                    case "korean": l = Locale.KOREA; break;
                    default: l = Locale.ENGLISH; break;
                }
            }
        } catch (IOException e) {
            l = null;  // (the first start: no config.ini yet)
        }
        if (l == null) return activity;
        final Configuration c = new Configuration(activity.getResources().getConfiguration());
        c.setLocale(l);
        return activity.createConfigurationContext(c);
    }

    private void build(ViewGroup over, boolean again) {
        final Context t = texts();
        final boolean page11 = Build.VERSION.SDK_INT >= 30;
        page = new LinearLayout(activity);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setBackgroundColor(Color.BLACK);
        page.setClickable(true);
        page.addOnLayoutChangeListener((v, l, top, r, b, ol, ot, or, ob) -> {  // (clear of cutouts and round corners at every shape)
            final int x = (r - l) / 12, y = (b - top) / 14;
            if (v.getPaddingLeft() != x || v.getPaddingTop() != y) v.post(() -> v.setPadding(x, y, x, y));
        });
        page.addView(text(t, again ? R.string.access_title_again : R.string.access_title, 0xffffe080, 26), row(2));
        page.addView(text(t, R.string.access_why, Color.WHITE, 20), row(4));
        page.addView(text(t, page11 ? R.string.access_switch : R.string.access_ask, Color.WHITE, 20), row(3));
        page.addView(text(t, R.string.access_without, Color.WHITE, 20), row(2));
        final LinearLayout buttons = new LinearLayout(activity);
        final TextView open = button(t, page11 ? R.string.access_open : R.string.access_continue, this::open);
        final TextView play = button(t, R.string.access_play, this::finish);
        final LinearLayout.LayoutParams left = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1);
        final LinearLayout.LayoutParams right = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1);
        left.rightMargin = right.leftMargin = 12;
        buttons.addView(open, left);
        buttons.addView(play, right);
        page.addView(buttons, row(2));
        over.addView(page, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        (again ? play : open).requestFocus();
        GameActivity.nativeLog("access: page" + (again ? " again" : ""));
        handler.post(watch);
    }

    private static LinearLayout.LayoutParams row(int weight) {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, weight);
    }

    private TextView text(Context t, int id, int colour, int size) {
        final TextView v = new TextView(activity);
        v.setTextLocale(t.getResources().getConfiguration().getLocales().get(0));
        v.setText(t.getString(id));
        v.setTextColor(colour);
        v.setGravity(Gravity.CENTER_VERTICAL);
        v.setAutoSizeTextTypeUniformWithConfiguration(8, size, 1, TypedValue.COMPLEX_UNIT_DIP);  // (fits its row on every screen)
        return v;
    }

    private TextView button(Context t, int id, Runnable act) {
        final TextView v = text(t, id, Color.WHITE, 20);
        v.setGravity(Gravity.CENTER);
        v.setPadding(16, 8, 16, 8);
        v.setFocusable(true);
        v.setFocusableInTouchMode(true);
        v.setOnFocusChangeListener((w, on) -> look(v, on));
        look(v, false);
        v.setOnClickListener(w -> act.run());
        v.setOnTouchListener((w, e) -> {  // (one tap is enough, focused or not)
            if (e.getAction() == MotionEvent.ACTION_UP) w.performClick();
            return true;
        });
        v.setOnKeyListener((w, key, e) -> {
            if (key != KeyEvent.KEYCODE_BUTTON_A && key != KeyEvent.KEYCODE_BUTTON_START && key != KeyEvent.KEYCODE_DPAD_CENTER && key != KeyEvent.KEYCODE_ENTER) return false;
            if (e.getAction() == KeyEvent.ACTION_UP) w.performClick();
            return true;
        });
        return v;
    }

    private static void look(TextView v, boolean on) {
        final GradientDrawable g = new GradientDrawable();
        g.setColor(on ? Color.WHITE : BLUE);
        g.setStroke(3, Color.WHITE);
        v.setBackground(g);
        v.setTextColor(on ? BLUE : Color.WHITE);
    }

    // Android 11 and newer: the system's own page with the switch. Older: its question; once refused for good, the app's page in the settings.
    private void open() {
        final Uri me = Uri.parse("package:" + activity.getPackageName());
        if (Build.VERSION.SDK_INT < 30 && !(refused && !activity.shouldShowRequestPermissionRationale(Manifest.permission.WRITE_EXTERNAL_STORAGE))) {
            activity.requestPermissions(new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE, Manifest.permission.READ_EXTERNAL_STORAGE}, REQUEST);
            return;
        }
        final java.util.ArrayList<Intent> ways = new java.util.ArrayList<>();
        if (Build.VERSION.SDK_INT >= 30) {
            ways.add(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, me));
            ways.add(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
        ways.add(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, me));
        for (Intent i : ways) {
            try {
                activity.startActivityForResult(i, REQUEST);
                inSettings = true;
                return;
            } catch (RuntimeException e) {
                GameActivity.nativeLog("access: no " + i.getAction());
            }
        }
    }

    /** Android's answer to its question (10 and older). */
    void answered() {
        refused = !allowed(activity);
    }

    // The switch is on: Android's page closes by itself and the game goes on.
    private final Runnable watch = new Runnable() {
        @Override
        public void run() {
            if (page == null) return;
            if (!allowed(activity)) {
                handler.postDelayed(this, 300);
                return;
            }
            if (activity.hasWindowFocus()) {
                finish();
                return;
            }
            // (closing it from here does not work: Android's page is a second one behind the one that was opened)
            if (inSettings) activity.startActivity(new Intent(activity, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
            inSettings = false;
            handler.postDelayed(this, 100);
        }
    };

    private void finish() {
        if (page == null) return;
        GameActivity.nativeLog("access: " + (allowed(activity) ? "given" : "not given"));
        ((ViewGroup) page.getParent()).removeView(page);
        page = null;
        done.run();
    }
}
