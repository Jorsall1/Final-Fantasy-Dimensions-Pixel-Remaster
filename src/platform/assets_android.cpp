// assets_android.cpp -- the game's files inside the APK (Android only; see assets_android.h).
//
// The APK is a ZIP whose assets/ entries are stored, not compressed (android/pack_apk.py, later the builder): each is a run of
// bytes of the one file. The APK is mapped once and an entry opens as a FILE* on its bytes, so nothing is unpacked, no space is
// used twice and an update can never leave old files behind.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM the data files on Android

#include "platform/assets_android.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <unordered_map>

namespace ffd::platform::apk {

namespace {

struct Entry {
    size_t at = 0, size = 0;
};

struct Index {
    uint8_t *map = nullptr;
    size_t size = 0;
    std::unordered_map<std::string, Entry> files;
    std::set<std::string> dirs;  // without the last slash

    uint32_t U16(size_t p) const { return static_cast<uint32_t>(map[p] | map[p + 1] << 8); }
    uint32_t U32(size_t p) const { return U16(p) | U16(p + 2) << 16; }

    Index() {
        const char *path = std::getenv("FFD_APK");
        const int fd = path ? open(path, O_RDONLY | O_CLOEXEC) : -1;
        if (fd < 0) {
            std::fprintf(stderr, "apk: cannot open %s\n", path ? path : "(FFD_APK not set)");
            return;
        }
        struct stat st{};
        if (fstat(fd, &st) == 0 && st.st_size > 22) {
            void *m = mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
            if (m != MAP_FAILED) map = static_cast<uint8_t *>(m), size = static_cast<size_t>(st.st_size);
        }
        close(fd);
        if (!map || !Read()) std::fprintf(stderr, "apk: %s cannot be read\n", path), files.clear(), dirs.clear();
    }

    bool Read() {
        // The end record: 22 bytes and a comment of up to 64 KB.
        size_t end = size - 22;
        const size_t low = end > 0xffff ? end - 0xffff : 0;
        while (U32(end) != 0x06054b50) {
            if (end == low) return false;
            --end;
        }
        size_t p = U32(end + 16);
        for (uint32_t left = U16(end + 10); left > 0; --left) {
            if (p + 46 > size || U32(p) != 0x02014b50) return false;
            const size_t name = U16(p + 28), skip = U16(p + 30) + U16(p + 32), local = U32(p + 42), bytes = U32(p + 24);
            if (p + 46 + name > size) return false;
            const std::string n(reinterpret_cast<const char *>(map + p + 46), name);
            if (n.compare(0, 7, "assets/") == 0 && n.back() != '/') {
                if (U16(p + 10) != 0) {
                    std::fprintf(stderr, "apk: %s is compressed\n", n.c_str());
                    return false;
                }
                if (local + 30 > size || U32(local) != 0x04034b50) return false;
                const size_t at = local + 30 + U16(local + 26) + U16(local + 28);
                if (at > size || bytes > size - at) return false;
                files[n] = {at, bytes};
                for (size_t s = n.rfind('/'); s != std::string::npos && dirs.insert(n.substr(0, s)).second; s = s ? n.rfind('/', s - 1) : std::string::npos) {}
            }
            p += 46 + name + skip;
        }
        return true;
    }
};

const Index &TheIndex() {
    static const Index index;
    return index;
}

// "a//b" -> "a/b" (the PC's file calls take both).
std::string Clean(const std::string &path) {
    std::string out;
    for (const char c : path)
        if (c != '/' || out.empty() || out.back() != '/') out += c;
    return out;
}

}  // namespace

bool IsAsset(const std::string &path) { return path.compare(0, 7, "assets/") == 0 || path == "assets"; }

bool FileExists(const std::string &path) { return TheIndex().files.count(Clean(path)) != 0; }

bool DirExists(const std::string &path) {
    std::string p = Clean(path);
    if (!p.empty() && p.back() == '/') p.pop_back();
    return TheIndex().dirs.count(p) != 0;
}

std::FILE *Open(const std::string &path) {
    const Index &x = TheIndex();
    const auto it = x.files.find(Clean(path));
    if (it == x.files.end() || it->second.size == 0) return nullptr;
    return fmemopen(x.map + it->second.at, it->second.size, "rb");
}

}  // namespace ffd::platform::apk
