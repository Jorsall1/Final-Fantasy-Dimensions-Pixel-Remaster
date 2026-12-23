// RatePickTest.java -- RatePick on the PC (android/checks.sh). An argument "canary": the first expectation is wrong, it must fail.
package com.ffd.pixelremaster;

public class RatePickTest {
    static int bad = 0;

    static void is(float want, int cap, float... rates) {
        final int i = RatePick.pick(rates, cap);
        final float got = i < 0 ? 0 : rates[i];
        if (got != want) {
            ++bad;
            System.out.println("cap " + cap + ": " + got + " Hz, not " + want);
        }
    }

    public static void main(String[] a) {
        is(a.length > 0 ? 90f : 60f, 60, 60f, 90f, 120f);
        is(59.94f, 60, 120f, 59.94f);
        is(120f, 60, 120f, 90f, 48f);
        is(90f, 60, 90f);
        is(120f, 120, 60f, 90f, 120f, 144f);
        is(144f, 120, 60f, 144f);
        is(90f, 120, 60f, 90f);
        is(144f, 0, 60f, 144f, 120f);
        is(60f, 0, 60f);
        is(0f, 60);
        System.out.println("RatePick: " + (bad == 0 ? "ok" : bad + " wrong"));
        System.exit(bad == 0 ? 0 : 1);
    }
}
