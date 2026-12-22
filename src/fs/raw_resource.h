// raw_resource.h -- res/raw/ files the engine pulls through the
// loadRawResourceBuffer / loadRawResourceTexture JNI callbacks, plus the
// data-root search that finds them and main.obb.
//
// Index order (SETTLED): 0 person.anmb2, 1 r_chocobo.png, 2 moogle.png.
//   * base.apk classes.dex, MainActivity.GetRawResourceID(int): 0 -> R.raw.person,
//     1 -> R.raw.r_chocobo, 2 -> R.raw.moogle, else -1 (loadRawResourceBuffer
//     returns null).
//   * libjniproxy.so GameClass::ResourceDownloadExec @ 0x3d9060..0x3d9124 agrees:
//     LoadAppResourceFile(1) and (2) go to LoadTextureFromICPBuffer
//     (MtxTextureManager slots 1, 2); LoadAppResourceFile(0) is kept as raw
//     bytes and handed to MtxAnmCtrl::SetAnimeData (the .anmb2).
//   tools/ffd-vita/loader/main.c load_raw_resource_buffer() matches;
//   tools/ffd_nx/source/jni_fake.c raw_resource_name() (0 moogle, 2 person) is wrong.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ffd::fs {

// Values are the JNI indices.
enum class RawResource : uint8_t {
    Person = 0,    // person.anmb2  (animation data)
    RChocobo = 1,  // r_chocobo.png (ICP texture)
    Moogle = 2,    // moogle.png    (ICP texture)
    Count,
};

const char *RawResourceFileName(RawResource r);

// JNI index -> resource (GetRawResourceID). False for out-of-range indices.
bool RawResourceFromJniIndex(int index, RawResource *out);

// Where the game data lives. A valid root has main.obb at <root>/main.obb or
// <root>/assets/main.obb, and res/raw/ at <root>/res/raw/.
//   Repo checkout:  orig/android            (assets/main.obb, res/raw/)
//   Windows export: FFD-pixel-remaster/assets       (main.obb, res/raw/)
struct DataRoot {
    std::string root;      // with trailing '/'
    std::string obb_path;  // full path to main.obb
    std::string raw_dir;   // full path to res/raw/, trailing '/'
};

// Resolve the data root. `override_dir` (from --data) is tried first; then
// <exe>/assets, ./assets, ./orig/android, <exe>/../orig/android,
// <exe>/../../orig/android. Returns false with *error listing what was tried.
bool FindDataRoot(const std::string &override_dir, DataRoot *out, std::string *error);

// Read res/raw/<file> into *out. The language suffix (res/raw-ja, ...) that
// ffd-vita appends is not handled yet: the Google Play dump has only res/raw/.
bool LoadRawResource(const DataRoot &root, RawResource r, std::vector<uint8_t> *out);

// Whole-file read helper (std::FILE; closes on every path -- ffd-vita's
// load_raw_resource_buffer leaks the FILE* because fclose follows return).
bool ReadWholeFile(const std::string &path, std::vector<uint8_t> *out);

}  // namespace ffd::fs
