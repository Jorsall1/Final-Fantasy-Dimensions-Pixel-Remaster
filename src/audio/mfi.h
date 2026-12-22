// mfi.h -- i-mode's own sounds (PHASE2.md T145, Milestone 205; ENHANCEMENT, beside the verified sound control).
//
// The i-mode game keeps its sounds in snd.dat (the scratchpad's entry "snd.dat", copied unchanged into
// assets/imode/<build>/snd.dat by tools/imode_snd/extract_snd.py): a big-endian header of 4 u32 group offsets; each group a u16
// count and that many u32 offsets relative to the group's start (an entry runs to the next offset, the last one to the next
// group). Group 0 holds the tunes (DoJa class s.d), group 2 the sound effects (s.b / s.c). Each entry is an MFi file ("melo"):
// NOTE DATA for the phone's synthesizer, no samples -- the port plays it with the small synth below.
//
// MFi as this reader knows it (no public specification; each rule is the file's own, see the Choices of summary 205):
//   "melo", u32 length of the rest, u16 header length, u8 data type, u8 data type 2, u8 track count, then the header's info
//   chunks (4-char tag, u16 length, data: "vers", "note" (1 = note events carry a velocity byte), "exst", "sorc", "supt",
//   "date", "titl", ...), then each track: "trac", u32 length, events. An event = u8 delta ticks + a status byte:
//   - status & 0x3f != 0x3f: a NOTE: channel = status >> 6 (four per track), key = status & 0x3f; u8 gate ticks; with
//     note == 1 a byte velocity << 2 | octave shift (0, +1, -2, -1 octaves).
//   - status 0xff: an EXTENDED event: u8 id; ids under 0xf0 carry one data byte, 0xf0 and up a u16 length and that many bytes.
//     The ids the reader knows: 0xb0 master volume (0..127), 0xc0..0xcf tempo (the id's low nibble = the timebase, the data
//     = beats per minute), 0xdf end of track; 0xe0 program, 0xe1 bank, 0xe2 volume, 0xe3 pan (32 = centre), 0xe4 pitch bend
//     (32 = centre, one step = 1/32 of the range), 0xe7 bend range (semitones), 0xe8 / 0xe9 the fine bend (32 = none, a step
//     = 1/32 of 0xe4's): the data byte's top two bits are the channel, its low six the value. An unknown id or status
//     stops the reader with a message (nothing is skipped silently).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ffd::audio::mfi {

enum class Kind : uint8_t { Note, MasterVolume, Tempo, Program, Bank, Volume, Pan, Bend, FineBend, BendRange, End, Count };
const char *KindName(Kind k);

struct Event {
    uint32_t tick = 0;  // absolute, in the song's ticks
    Kind kind = Kind::End;
    uint8_t track = 0;
    uint8_t channel = 0;  // 0..15 = track * 4 + the event's own channel bits
    int32_t a = 0;        // note: key; tempo: timebase; others: the value
    int32_t b = 0;        // note: gate ticks; tempo: beats per minute
    int32_t c = 0;        // note: velocity 0..63
    int32_t d = 0;        // note: octave shift in octaves
};

struct Song {
    std::string version;     // "vers"
    int note_bytes = 3;      // 3, or 4 with "note" == 1
    int tracks = 0;          // the header's count (= the "trac" chunks read)
    std::vector<Event> events;  // every event, in track order then file order
    std::vector<uint32_t> track_end;  // each track's end-of-track tick (the sum of its deltas)
    uint32_t length_ticks = 0;        // the longest track
    uint32_t notes_end = 0;           // the last note's end (tick + gate)
    size_t bytes_read = 0;            // = the file's size when every byte was consumed
    int count[static_cast<size_t>(Kind::Count)] = {};
};

// Reads an MFi file. False with *why on anything the reader does not know or a short / inconsistent chunk.
bool Parse(const uint8_t *data, size_t size, Song *out, std::string *why);

// snd.dat's entry (group, index); false when it is not there or empty.
bool SndDatEntry(const std::vector<uint8_t> &snd, int group, int index, std::vector<uint8_t> *out);

// The song's seconds per tick at a tempo event (60 / (bpm * timebase)); the timebase by the id's low nibble.
int Timebase(int nibble);

// Renders the song to interleaved stereo 16-bit PCM at `rate` (the synth: ENHANCEMENT; see mfi.cpp's head).
std::vector<int16_t> Render(const Song &song, int rate);

}  // namespace ffd::audio::mfi
