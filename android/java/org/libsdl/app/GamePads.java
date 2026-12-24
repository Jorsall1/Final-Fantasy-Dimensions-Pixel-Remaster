// GamePads.java -- SDL's pad list with the game's rules (in SDL's package: its handler classes are not public).
//
// SDL lists every device that calls itself a pad, a joystick or a D-pad. Here: one without a pad's buttons (volume keys, a fingerprint
// reader, a remote) gets none, so it never counts as a pad; the numbered buttons of generic pads are told as they are (SDL claims
// all buttons for a pad with 13 or more); triggers in the right stick's place are marked for the native side.
//
// This software may be modified and distributed under the terms of the MIT license.
package org.libsdl.app;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.util.ArrayList;
import java.util.List;

public final class GamePads extends SDLJoystickHandler_API19 {
    public static final int TRIGGERS_AT_2 = 0x4000;  // (in the axis mask; SDL uses 0x3f and 0x8000)

    /** Before SDLActivity.onCreate: SDL makes its own handler only when there is none. */
    public static void install() {
        if (!(SDLControllerManager.mJoystickHandler instanceof GamePads)) SDLControllerManager.mJoystickHandler = new GamePads();
    }

    // SDL's button numbers (SDL_sysjoystick.c keycode_to_SDL)
    private static final int[][] KEYS = {
        {KeyEvent.KEYCODE_BUTTON_A, 0}, {KeyEvent.KEYCODE_BUTTON_B, 1}, {KeyEvent.KEYCODE_BUTTON_X, 2}, {KeyEvent.KEYCODE_BUTTON_Y, 3},
        {KeyEvent.KEYCODE_BACK, 4}, {KeyEvent.KEYCODE_BUTTON_SELECT, 4}, {KeyEvent.KEYCODE_BUTTON_MODE, 5}, {KeyEvent.KEYCODE_MENU, 6},
        {KeyEvent.KEYCODE_BUTTON_START, 6}, {KeyEvent.KEYCODE_BUTTON_THUMBL, 7}, {KeyEvent.KEYCODE_BUTTON_THUMBR, 8},
        {KeyEvent.KEYCODE_BUTTON_L1, 9}, {KeyEvent.KEYCODE_BUTTON_R1, 10}, {KeyEvent.KEYCODE_DPAD_UP, 11}, {KeyEvent.KEYCODE_DPAD_DOWN, 12},
        {KeyEvent.KEYCODE_DPAD_LEFT, 13}, {KeyEvent.KEYCODE_DPAD_RIGHT, 14}, {KeyEvent.KEYCODE_BUTTON_L2, 15}, {KeyEvent.KEYCODE_BUTTON_R2, 16},
        {KeyEvent.KEYCODE_BUTTON_C, 17}, {KeyEvent.KEYCODE_BUTTON_Z, 18}, {KeyEvent.KEYCODE_BUTTON_1, 20}, {KeyEvent.KEYCODE_BUTTON_2, 21},
        {KeyEvent.KEYCODE_BUTTON_3, 22}, {KeyEvent.KEYCODE_BUTTON_4, 23}, {KeyEvent.KEYCODE_BUTTON_5, 24}, {KeyEvent.KEYCODE_BUTTON_6, 25},
        {KeyEvent.KEYCODE_BUTTON_7, 26}, {KeyEvent.KEYCODE_BUTTON_8, 27}, {KeyEvent.KEYCODE_BUTTON_9, 28}, {KeyEvent.KEYCODE_BUTTON_10, 29},
        {KeyEvent.KEYCODE_BUTTON_11, 30}, {KeyEvent.KEYCODE_BUTTON_12, 31}};

    private final ArrayList<Integer> order = new ArrayList<>();  // (the devices as SDL counts them)

    /** The pad SDL counts as `index` was opened: its axes rest. (SDL takes an axis' first value for its rest: a first full push, a D-pad
     *  told as a stick for one, would be lost.) */
    public static void rest(int index) {
        if (SDLControllerManager.mJoystickHandler instanceof GamePads) ((GamePads) SDLControllerManager.mJoystickHandler).restAt(index);
    }

    private void restAt(int index) {
        order.removeIf(id -> getJoystick(id) == null);
        if (index < 0 || index >= order.size()) return;
        final SDLJoystick j = getJoystick(order.get(index));
        for (int i = 0; i < j.axes.size(); ++i) {
            final InputDevice.MotionRange r = j.axes.get(i);
            final float v = r.getRange() > 0 ? -r.getMin() / r.getRange() * 2f - 1f : 0f;
            SDLControllerManager.onNativeJoy(j.device_id, i, Math.max(-1f, Math.min(1f, v)));
        }
    }

    /** A device with a pad's buttons (a volume key's or a fingerprint reader's has none). */
    public static boolean isPad(InputDevice d) {
        return d != null && !d.isVirtual() && SDLControllerManager.isDeviceSDLJoystick(d.getId()) && mask(d) != 0;
    }

    public static boolean any() {
        for (int id : InputDevice.getDeviceIds())
            if (isPad(InputDevice.getDevice(id))) return true;
        return false;
    }

    @Override
    public int getButtonMask(InputDevice device) {
        order.add(device.getId());
        return mask(device);
    }

    private static int mask(InputDevice device) {
        final int[] codes = new int[KEYS.length];
        for (int i = 0; i < codes.length; ++i) codes[i] = KEYS[i][0];
        final boolean[] has = device.hasKeys(codes);
        int mask = 0;
        for (int i = 0; i < codes.length; ++i)
            if (has[i]) mask |= 1 << KEYS[i][1];
        final boolean letters = Integer.bitCount(mask & 0xf) >= 2, numbers = (mask & 0xf00000) == 0xf00000;
        if (!letters && !numbers) return 0;  // (no pad: nothing to play with)
        return letters ? mask : mask & ~0xf;
    }

    @Override
    public int getAxisMask(List<InputDevice.MotionRange> ranges) {
        int mask = super.getAxisMask(ranges);
        if ((ranges.size() == 4 || ranges.size() == 5) && trigger(ranges.get(2)) && trigger(ranges.get(3))) mask |= TRIGGERS_AT_2;
        return mask;
    }

    private static boolean trigger(InputDevice.MotionRange r) {
        final int a = r.getAxis();
        return a == MotionEvent.AXIS_LTRIGGER || a == MotionEvent.AXIS_RTRIGGER || a == MotionEvent.AXIS_BRAKE || a == MotionEvent.AXIS_GAS;
    }
}
