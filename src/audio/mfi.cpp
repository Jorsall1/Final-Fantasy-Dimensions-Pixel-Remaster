// mfi.cpp -- the MFi reader and its small synth (PHASE2.md T145, Milestone 205). See mfi.h for the format.
//
// PARITY: ENHANCEMENT (no original synth exists to copy: a DoCoMo phone's chip played these notes). The synth's choices, listed
// in summary 205: key 0 = MIDI note 45 (A2); every instrument one tone -- a band-limited square wave (polyBLEP), 2 ms attack,
// 20 ms release after the gate; a note's level = velocity / 63 x channel volume / 63 x master volume / 127; the pitch bend
// = (bend - 32 + (fine - 32) / 32) / 32 x the bend range in semitones, taking effect at its tick (no glide: the file steps
// it every 2 ticks itself); pan 32 = centre, 0 = left, 63 = right; every note sounds on its own (no voice limit).
//
// This software may be modified and distributed under the terms of the MIT license.
#include "audio/mfi.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ffd::audio::mfi {
namespace {

// PARITY: GLUE-ADAPTER the file's big-endian words (T145)
uint32_t U32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
}
// PARITY: GLUE-ADAPTER the file's big-endian words (T145)
uint16_t U16(const uint8_t *p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

constexpr int kKeyBase = 45;                      // key 0 = A2 (choice)
constexpr int kOctave[4] = {0, 1, -2, -1};        // the velocity byte's low two bits
constexpr double kAttack = 0.002, kRelease = 0.020;  // seconds (choice)
constexpr double kVoiceLevel = 0.30;                 // one full-level note's share of full scale (choice)

// PARITY: GLUE-ADAPTER the reader's message (T145)
bool Fail(std::string *why, const std::string &w) {
    if (why) *why = w;
    return false;
}

}  // namespace

// PARITY: ENHANCEMENT T145 (Milestone 205): the MFi reader's event names
const char *KindName(Kind k) {
    static constexpr const char *kNames[] = {"note", "master volume", "tempo", "program", "bank", "volume", "pan",
                                             "bend", "fine bend", "bend range", "end of track"};
    const size_t i = static_cast<size_t>(k);
    return i < sizeof kNames / sizeof kNames[0] ? kNames[i] : "?";
}

// PARITY: ENHANCEMENT T145 (Milestone 205): the tempo events' timebase
int Timebase(int nibble) {
    static constexpr int kBase[16] = {6, 12, 24, 48, 96, 192, 384, 0, 15, 30, 60, 120, 240, 480, 960, 0};
    return nibble >= 0 && nibble < 16 ? kBase[nibble] : 0;
}

// PARITY: ENHANCEMENT T145 (Milestone 205): snd.dat's group table
bool SndDatEntry(const std::vector<uint8_t> &snd, int group, int index, std::vector<uint8_t> *out) {
    out->clear();
    if (snd.size() < 16 || group < 0 || group > 3 || index < 0) return false;
    const uint32_t go = U32(snd.data() + 4 * group);
    const uint32_t gend = group < 3 ? U32(snd.data() + 4 * (group + 1)) : static_cast<uint32_t>(snd.size());
    if (go + 2 > snd.size() || gend > snd.size() || gend < go) return false;
    const uint16_t n = U16(snd.data() + go);
    if (index >= n || go + 2 + 4u * n > gend) return false;
    const uint32_t a = go + U32(snd.data() + go + 2 + 4 * index);
    const uint32_t b = index + 1 < n ? go + U32(snd.data() + go + 2 + 4 * (index + 1)) : gend;
    if (a > b || b > gend) return false;
    out->assign(snd.begin() + a, snd.begin() + b);
    return !out->empty();
}

// PARITY: ENHANCEMENT T145 (Milestone 205): the MFi reader
bool Parse(const uint8_t *d, size_t size, Song *song, std::string *why) {
    *song = Song{};
    if (size < 13 || std::memcmp(d, "melo", 4) != 0) return Fail(why, "not an MFi file (no \"melo\")");
    if (U32(d + 4) + 8 != size) return Fail(why, "the length word " + std::to_string(U32(d + 4)) + " is not the file's");
    const size_t hlen = U16(d + 8);
    const size_t hend = 10 + hlen;
    if (hend > size) return Fail(why, "the header runs past the file");
    song->tracks = d[12];
    size_t p = 13;
    while (p < hend) {  // the info chunks
        if (p + 6 > hend) return Fail(why, "a short info chunk at " + std::to_string(p));
        const std::string tag(reinterpret_cast<const char *>(d + p), 4);
        const size_t n = U16(d + p + 4);
        if (p + 6 + n > hend) return Fail(why, "info chunk " + tag + " runs past the header");
        const uint8_t *v = d + p + 6;
        if (tag == "vers") song->version.assign(reinterpret_cast<const char *>(v), n);
        else if (tag == "note") {
            if (n != 2 || U16(v) > 1) return Fail(why, "note chunk of an unknown kind");
            song->note_bytes = U16(v) == 1 ? 4 : 3;
        } else if (tag != "exst" && tag != "sorc" && tag != "supt" && tag != "date" && tag != "titl" && tag != "copy" &&
                   tag != "prot" && tag != "auth") {
            return Fail(why, "unknown info chunk \"" + tag + "\"");
        }
        p += 6 + n;
    }
    if (p != hend) return Fail(why, "the info chunks do not end at the header's end");
    for (int t = 0; t < song->tracks; ++t) {
        if (p + 8 > size || std::memcmp(d + p, "trac", 4) != 0) return Fail(why, "track " + std::to_string(t) + " missing");
        const size_t n = U32(d + p + 4);
        const size_t q0 = p + 8, end = q0 + n;
        if (end > size) return Fail(why, "track " + std::to_string(t) + " runs past the file");
        uint32_t tick = 0;
        bool ended = false;
        size_t q = q0;
        while (q < end) {
            if (ended) return Fail(why, "events after the end of track " + std::to_string(t));
            if (q + 2 > end) return Fail(why, "a short event in track " + std::to_string(t));
            tick += d[q];
            const uint8_t st = d[q + 1];
            Event e;
            e.tick = tick;
            e.track = static_cast<uint8_t>(t);
            if ((st & 0x3f) != 0x3f) {
                if (q + static_cast<size_t>(song->note_bytes) > end)  // (delta, status, gate[, velocity])
                    return Fail(why, "a short note in track " + std::to_string(t));
                e.kind = Kind::Note;
                e.channel = static_cast<uint8_t>(t * 4 + (st >> 6));
                e.a = kKeyBase + (st & 0x3f);
                e.b = d[q + 2];
                e.c = 63;
                if (song->note_bytes == 4) {
                    e.c = d[q + 3] >> 2;
                    e.d = kOctave[d[q + 3] & 3];
                    e.a += 12 * e.d;
                }
                song->notes_end = std::max(song->notes_end, tick + static_cast<uint32_t>(e.b));
                q += static_cast<size_t>(song->note_bytes);
            } else if (st == 0xff) {
                if (q + 3 > end) return Fail(why, "a short extended event in track " + std::to_string(t));
                const uint8_t id = d[q + 2];
                if (id >= 0xf0) {
                    char b[96];
                    std::snprintf(b, sizeof b, "extended event 0x%02x (variable length) at byte %zu: unknown", id, q);
                    return Fail(why, b);
                }
                if (q + 4 > end) return Fail(why, "a short extended event in track " + std::to_string(t));
                const uint8_t v = d[q + 3];
                e.channel = static_cast<uint8_t>(t * 4 + (v >> 6));
                e.a = v & 0x3f;
                if (id == 0xb0) e.kind = Kind::MasterVolume, e.a = v, e.channel = 0;
                else if ((id & 0xf0) == 0xc0) {
                    e.kind = Kind::Tempo, e.a = Timebase(id & 0x0f), e.b = v, e.channel = 0;
                    if (e.a == 0 || v == 0) {
                        char b[80];
                        std::snprintf(b, sizeof b, "tempo event 0x%02x 0x%02x: unknown timebase or zero tempo", id, v);
                        return Fail(why, b);
                    }
                } else if (id == 0xdf) e.kind = Kind::End, e.a = v, e.channel = 0, ended = true;
                else if (id == 0xe0) e.kind = Kind::Program;
                else if (id == 0xe1) e.kind = Kind::Bank;
                else if (id == 0xe2) e.kind = Kind::Volume;
                else if (id == 0xe3) e.kind = Kind::Pan;
                else if (id == 0xe4) e.kind = Kind::Bend;
                else if (id == 0xe7) e.kind = Kind::BendRange;
                else if (id == 0xe8 || id == 0xe9) e.kind = Kind::FineBend;
                else {
                    char b[80];
                    std::snprintf(b, sizeof b, "extended event 0x%02x at byte %zu: unknown", id, q);
                    return Fail(why, b);
                }
                q += 4;
            } else {
                char b[80];
                std::snprintf(b, sizeof b, "status 0x%02x at byte %zu: unknown", st, q);
                return Fail(why, b);
            }
            ++song->count[static_cast<size_t>(e.kind)];
            song->events.push_back(e);
        }
        if (q != end) return Fail(why, "track " + std::to_string(t) + "'s last event runs past its chunk");
        if (!ended) return Fail(why, "track " + std::to_string(t) + " has no end-of-track event");
        song->track_end.push_back(tick);
        song->length_ticks = std::max(song->length_ticks, tick);
        p = end;
    }
    if (p != size) return Fail(why, std::to_string(size - p) + " bytes after the last track");
    if (song->count[static_cast<size_t>(Kind::Tempo)] == 0) return Fail(why, "no tempo event");
    song->bytes_read = p;
    return true;
}

// PARITY: ENHANCEMENT T145 (Milestone 205): the synth
std::vector<int16_t> Render(const Song &song, int rate) {
    // Every event in time order (a stable sort keeps the file's order inside one tick).
    std::vector<Event> ev = song.events;
    std::stable_sort(ev.begin(), ev.end(), [](const Event &x, const Event &y) { return x.tick < y.tick; });
    // The tick -> sample map from the tempo events.
    struct Seg {
        uint32_t tick;
        double sample, per_tick;
    };
    std::vector<Seg> segs;
    for (const Event &e : ev) {
        if (e.kind != Kind::Tempo) continue;
        const double per = 60.0 * rate / (static_cast<double>(e.b) * e.a);
        const double s = segs.empty() ? 0.0 : segs.back().sample + (e.tick - segs.back().tick) * segs.back().per_tick;
        segs.push_back({e.tick, s, per});
    }
    if (segs.empty()) return {};
    auto at = [&](uint32_t tick) {
        const Seg *g = &segs.front();
        for (const Seg &s : segs)
            if (s.tick <= tick) g = &s;
        return g->sample + (static_cast<double>(tick) - g->tick) * g->per_tick;
    };
    struct Chan {
        int volume = 63, pan = 32, bend = 32, fine = 32, range = 2;
    };
    struct Note {
        int ch, key, vel;
        size_t on, off;  // samples
        double phase = 0.0;
    };
    Chan ch[16];
    int master = 127;
    std::vector<Note> notes;
    const size_t total = static_cast<size_t>(std::ceil(at(song.length_ticks))) + static_cast<size_t>(kRelease * rate) + 1;
    std::vector<float> l(total, 0.f), r(total, 0.f);
    const size_t attack = static_cast<size_t>(kAttack * rate), release = static_cast<size_t>(kRelease * rate);
    auto blep = [](double t, double dt) {  // polyBLEP
        if (t < dt) {
            t /= dt;
            return t + t - t * t - 1.0;
        }
        if (t > 1.0 - dt) {
            t = (t - 1.0) / dt;
            return t * t + t + t + 1.0;
        }
        return 0.0;
    };
    // Render span by span between events: the channel state is constant inside one.
    size_t k = 0;
    size_t pos = 0;
    while (pos < total) {
        while (k < ev.size() && static_cast<size_t>(std::llround(at(ev[k].tick))) <= pos) {
            const Event &e = ev[k++];
            Chan &c = ch[e.channel & 15];
            switch (e.kind) {
                case Kind::Note: {
                    const size_t on = static_cast<size_t>(std::llround(at(e.tick)));
                    const size_t off = static_cast<size_t>(std::llround(at(e.tick + static_cast<uint32_t>(e.b))));
                    notes.push_back({e.channel & 15, e.a, e.c, on, off});
                    break;
                }
                case Kind::MasterVolume: master = e.a; break;
                case Kind::Volume: c.volume = e.a; break;
                case Kind::Pan: c.pan = e.a; break;
                case Kind::Bend: c.bend = e.a; break;
                case Kind::FineBend: c.fine = e.a; break;
                case Kind::BendRange: c.range = e.a; break;
                case Kind::Tempo: case Kind::Program: case Kind::Bank: case Kind::End: case Kind::Count: break;
            }
        }
        const size_t next = k < ev.size() ? std::min(total, static_cast<size_t>(std::llround(at(ev[k].tick)))) : total;
        const size_t stop = std::max(next, pos + 1);
        for (Note &n : notes) {
            if (n.off + release <= pos) continue;
            const Chan &c = ch[n.ch];
            const double semis = (c.bend - 32 + (c.fine - 32) / 32.0) / 32.0 * c.range;
            const double f = 440.0 * std::pow(2.0, (n.key - 69 + semis) / 12.0);
            const double dt = f / rate;
            const double level = kVoiceLevel * n.vel / 63.0 * c.volume / 63.0 * master / 127.0;
            const double pl = std::min(1.0, (64 - c.pan) / 32.0), pr = std::min(1.0, c.pan / 32.0);
            for (size_t i = pos; i < stop && i < total; ++i) {
                if (i < n.on || i >= n.off + release) continue;
                double env = 1.0;
                if (i - n.on < attack) env = static_cast<double>(i - n.on) / attack;
                if (i >= n.off) env *= 1.0 - static_cast<double>(i - n.off) / release;
                double s = n.phase < 0.5 ? 1.0 : -1.0;
                s += blep(n.phase, dt);
                s -= blep(std::fmod(n.phase + 0.5, 1.0), dt);
                n.phase += dt;
                if (n.phase >= 1.0) n.phase -= 1.0;
                const float v = static_cast<float>(s * env * level);
                l[i] += static_cast<float>(v * pl);
                r[i] += static_cast<float>(v * pr);
            }
        }
        pos = stop;
    }
    std::vector<int16_t> out(total * 2);
    for (size_t i = 0; i < total; ++i) {
        out[2 * i] = static_cast<int16_t>(std::clamp(std::lround(l[i] * 32767.f), -32768L, 32767L));
        out[2 * i + 1] = static_cast<int16_t>(std::clamp(std::lround(r[i] * 32767.f), -32768L, 32767L));
    }
    return out;
}

}  // namespace ffd::audio::mfi
