// core.h -- the PC builder's work without its window: finds the player's FFD 1.2.0 files, checks them, builds the game folder.
// The player's files are only ever read. No network.
#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace bld {
struct Bytes {
    const uint8_t *p = nullptr;
    uint64_t n = 0;
    std::shared_ptr<void> hold;  // keeps the mapping / buffer alive
};
struct Entry {
    std::string name;
    uint32_t method = 0, crc = 0;
    uint64_t csize = 0, usize = 0, off = 0;
};
struct Zip {
    Bytes data;
    std::vector<Entry> entries;
    bool Open(const Bytes &b);
    // false: the data is cut off or damaged
    bool Read(const Entry &e, Bytes *out) const;
    const Entry *Find(const std::string &name) const;
};
struct Need {  // one line of the pack's files.txt
    std::string sha, kind, path;
    uint64_t size = 0;
};
enum class State { Missing, Bad, Other, Ok };  // Bad: damaged / cut off; Other: a different version
struct Sources {
    Bytes obb;
    State obb_state = State::Missing;
    std::map<std::string, Bytes> res;  // by its path in the APK
    State res_state = State::Missing;
    std::string version;  // of the APK seen (its manifest), if any
    bool other_app = false;
    std::vector<std::wstring> seen;
};
struct Pack {
    Zip zip;
    std::vector<Need> files;
    bool Open(const std::wstring &path, std::wstring *why);
};
using Progress = std::function<void(int permille, const std::wstring &what)>;

std::wstring W(const std::string &s);
std::string U8(const std::wstring &s);
std::string Sha256(const uint8_t *p, uint64_t n);
bool MapFile(const std::wstring &path, Bytes *out);
std::wstring ExeDir();
// Adds what the player gave (files or folders) to `s`; checks sizes and checksums.
void Scan(const std::vector<std::wstring> &paths, const Pack &pack, Sources *s);
// What is wrong or missing, in plain words ("" = all there).
std::wstring Explain(const Sources &s);
// The folder a chosen place means: itself when new, empty or an earlier build; else a folder of its own inside it.
std::wstring TargetFor(const std::wstring &chosen);
bool IsGameFolder(const std::wstring &dir);
// Builds into <out>.partial, checks every file again, then puts it in place; an earlier build's saves and own pictures are kept.
bool Build(const Pack &pack, const Sources &s, const std::wstring &out, const Progress &pr, std::wstring *why);
}  // namespace bld
