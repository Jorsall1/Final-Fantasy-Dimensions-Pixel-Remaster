// raw_resource.cpp -- see raw_resource.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM res/raw access (Android: JNI loadRawResourceBuffer)

#include "fs/raw_resource.h"

#include <cstdio>
#include <memory>

#include "fs/obb_archive.h"
#include "platform/platform.h"

namespace ffd::fs {

namespace {

std::string WithSlash(std::string p) {
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p.push_back('/');
    return p;
}

bool TryRoot(const std::string &dir, DataRoot *out) {
    if (dir.empty() || !platform::DirExists(dir)) return false;
    const std::string root = WithSlash(dir);
    const std::string raw = root + "res/raw/";
    if (!platform::DirExists(raw)) return false;
    for (const char *rel : {"main.obb", "assets/main.obb"}) {
        if (platform::FileExists(root + rel)) {
            out->root = root;
            out->obb_path = root + rel;
            out->raw_dir = raw;
            return true;
        }
    }
    return false;
}

}  // namespace

const char *RawResourceFileName(RawResource r) {
    switch (r) {
        case RawResource::Moogle: return "moogle.png";
        case RawResource::RChocobo: return "r_chocobo.png";
        case RawResource::Person: return "person.anmb2";
        default: return nullptr;
    }
}

bool RawResourceFromJniIndex(int index, RawResource *out) {
    if (index < 0 || index >= static_cast<int>(RawResource::Count)) return false;
    *out = static_cast<RawResource>(index);
    return true;
}

bool FindDataRoot(const std::string &override_dir, DataRoot *out, std::string *error) {
    const std::string base = platform::GetBasePath();
    std::vector<std::string> tried;
    std::vector<std::string> candidates;
    if (!override_dir.empty()) {
        candidates = {override_dir};  // explicit choice: do not silently fall back
    } else {
        candidates = {base + "assets", "assets", "orig/android", base + "../orig/android",
                      base + "../../orig/android"};
    }
    for (const std::string &c : candidates) {
        if (TryRoot(c, out)) return true;
        tried.push_back(c);
    }
    if (error) {
        std::string msg = "no data root (main.obb + res/raw/) found; tried:";
        for (const auto &t : tried) msg += "\n  " + t;
        *error = msg;
    }
    return false;
}

bool ReadWholeFile(const std::string &path, std::vector<uint8_t> *out) {
    out->clear();
    std::unique_ptr<std::FILE, int (*)(std::FILE *)> f(std::fopen(path.c_str(), "rb"), &std::fclose);
    if (!f) return false;
    NoteFileOpened(path);
    if (std::fseek(f.get(), 0, SEEK_END) != 0) return false;
    const long size = std::ftell(f.get());
    if (size < 0 || std::fseek(f.get(), 0, SEEK_SET) != 0) return false;
    out->resize(static_cast<size_t>(size));
    if (size > 0 && std::fread(out->data(), 1, out->size(), f.get()) != out->size()) {
        out->clear();
        return false;
    }
    return true;
}

bool LoadRawResource(const DataRoot &root, RawResource r, std::vector<uint8_t> *out) {
    const char *name = RawResourceFileName(r);
    return name && ReadWholeFile(root.raw_dir + name, out);
}

}  // namespace ffd::fs
