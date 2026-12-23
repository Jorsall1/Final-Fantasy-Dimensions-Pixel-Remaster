// RatePick.java -- which of the screen's refresh rates suits the FPS Cap (tested on the PC: android/test/RatePickTest.java).
//
// This software may be modified and distributed under the terms of the MIT license.
package com.ffd.pixelremaster;

final class RatePick {
    private RatePick() {
    }

    /** The place in `rates` for `cap` pictures a second (0: uncapped = the fastest): the slowest whole multiple of the cap (every picture
     *  stays up equally long, and the battery lasts), else the slowest above it, else the fastest. -1: no rates. */
    static int pick(float[] rates, int cap) {
        int best = -1, above = -1, fastest = -1;
        for (int i = 0; i < rates.length; ++i) {
            if (fastest < 0 || rates[i] > rates[fastest]) fastest = i;
            if (cap <= 0 || rates[i] < cap - 0.5f) continue;
            if (above < 0 || rates[i] < rates[above]) above = i;
            final float n = rates[i] / cap;
            if (Math.abs(n - Math.round(n)) < 0.01f * n && (best < 0 || rates[i] < rates[best])) best = i;
        }
        return best >= 0 ? best : above >= 0 ? above : fastest;
    }
}
