#!/usr/bin/env python3
"""check_audio_trace.py -- playtest bug B3 (Milestone 107): the mixer does what the verified SoundCtrlClass ordered.

Reads FFD_AUDIO_TRACE's lines (one per tick; per channel "<ordered playing> <millibel> <file> : <mixer playing> <gain>
<ran out>") and fails when a channel sounds that was stopped, is silent that should sound (a one-shot that ran out has one
update to be stopped), or has another gain than its millibel value. Channel 0 is the only music player, so a jingle and a
tune can never sound together; `--jingle snd1_3.dat --then snd0_18.dat` asks for the inn's sequence: the tune, the jingle
alone, the tune again.
M148 (B3's follow-up): with the null device each channel's field ends with the mixed sound since the last line (max |sample|): a
channel the mixer had stopped on the line before and on this one must have mixed nothing; every span of 15+ ticks it plays with a
gain above 0 must have mixed sound somewhere.

usage: check_audio_trace.py <trace> [--jingle FILE --then FILE]
"""
import sys


def main():
    a = sys.argv[1:]
    opt = {a[i]: a[i + 1] for i in range(1, len(a) - 1) if a[i].startswith("--")}
    bad, ticks, late, music = 0, 0, [0, 0, 0], []
    prev, span, heard, measured, sounded = [0, 0, 0], [0, 0, 0], [False] * 3, 0, 0
    def mixed(ch, sounds, gain, peak, tick):
        nonlocal bad, measured, sounded
        if peak == "-": return
        measured += 1
        peak = int(peak)
        sounded += peak > 0
        if not prev[ch] and not sounds and peak:
            bad += 1
            if bad <= 5: print("audio trace: tick %s channel %d: stopped, but %d mixed" % (tick, ch, peak))
        if sounds and float(gain) > 0:
            span[ch] += 1
            heard[ch] = heard[ch] or peak > 0
        else:
            if span[ch] >= 15 and not heard[ch]:
                bad += 1
                if bad <= 5: print("audio trace: tick %s channel %d: played %d ticks, nothing mixed" % (tick, ch, span[ch]))
            span[ch], heard[ch] = 0, False
        prev[ch] = sounds
    for line in open(a[0]):
        p = line.split("|")
        ticks += 1
        for ch in range(3):
            f = p[1 + ch].split()
            want, mb, name, _, sounds, gain, out = f[:7]
            mixed(ch, int(f[4]), gain, f[7] if len(f) > 7 else "-", p[0].strip())
            want, sounds, out = int(want), int(sounds), int(out)
            late[ch] = late[ch] + 1 if want and not sounds and out else 0
            level = 0.0 if int(mb) <= -9600 else 0.70 * 10 ** (int(mb) / 2000)
            wrong = (sounds and not want) or (want and not sounds and late[ch] != 1) or \
                (sounds and abs(float(gain) - level) > 0.001)
            if wrong:
                bad += 1
                if bad <= 5:
                    print("audio trace: tick %s channel %d: ordered %s, mixer %s" % (p[0].strip(), ch, p[1 + ch].split(":")[0],
                                                                                   p[1 + ch].split(":")[1]))
            if ch == 0 and sounds and (not music or music[-1] != name):
                music.append(name)
    if "--jingle" in opt:
        j, t = opt["--jingle"], opt["--then"]
        if music != [t, j, t]:
            bad += 1
            print("audio trace: the music was %s, want %s" % (music, [t, j, t]))
    for ch in range(3):
        if span[ch] >= 15 and not heard[ch]:
            bad += 1
            print("audio trace: channel %d: played %d ticks to the end, nothing mixed" % (ch, span[ch]))
    print("audio trace: %d ticks, %d wrong, music %s%s" % (ticks, bad, " ".join(music),
          ", mixed sound checked on %d channel ticks (%d with sound)" % (measured, sounded) if measured else ""))
    return 1 if bad or not ticks else 0


if __name__ == "__main__":
    sys.exit(main())
