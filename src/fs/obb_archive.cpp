// obb_archive.cpp -- see obb_archive.h for the verified on-disk layout.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM main.obb access (Android: MtxFileManager over the Java asset / OBB path)

#include "fs/obb_archive.h"

#include <climits>
#include <cstdlib>
#include <mutex>
#include <cstring>

#include "platform/platform.h"


namespace ffd::fs {

namespace {

constexpr char kMagic[4] = {'F', 'F', 'D', 'L'};
constexpr uint32_t kDirHeaderTag = 16;
constexpr size_t kDirHeaderSize = 20;  // magic + 4 x u32
constexpr size_t kDirEntrySize = 24;
// Sanity caps: the v1.2.0 file has 80 blocks and 2533 entries.
constexpr uint32_t kMaxBlocks = 1u << 16;
constexpr uint32_t kMaxEntries = 1u << 20;

uint32_t LoadU32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t LoadU64(const uint8_t *p) {
    return static_cast<uint64_t>(LoadU32(p)) | (static_cast<uint64_t>(LoadU32(p + 4)) << 32);
}

uint32_t LoadU32Xor(const uint8_t *p) {
    const uint8_t b[4] = {static_cast<uint8_t>(p[0] ^ ObbArchive::kXorKey),
                          static_cast<uint8_t>(p[1] ^ ObbArchive::kXorKey),
                          static_cast<uint8_t>(p[2] ^ ObbArchive::kXorKey),
                          static_cast<uint8_t>(p[3] ^ ObbArchive::kXorKey)};
    return LoadU32(b);
}

uint32_t LoadU32Be(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

// Walk PNG chunks to IEND, checking every chunk stays in bounds.
bool PngIsWellFormed(const std::vector<uint8_t> &d) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (d.size() < 8 || std::memcmp(d.data(), sig, 8) != 0) return false;
    size_t pos = 8;
    while (pos + 12 <= d.size()) {
        const uint32_t len = LoadU32Be(&d[pos]);
        if (len > d.size() - pos - 12) return false;
        if (std::memcmp(&d[pos + 4], "IEND", 4) == 0) return true;
        pos += 12 + static_cast<size_t>(len);
    }
    return false;
}

std::string Signature(const std::vector<uint8_t> &d) {
    auto starts = [&](const char *s, size_t n) { return d.size() >= n && std::memcmp(d.data(), s, n) == 0; };
    if (starts("\x89PNG", 4)) return "PNG";
    if (starts("OggS", 4)) return "OggS";
    if (starts("ICP\0", 4)) return "ICP0";
    if (starts("ICP\1", 4)) return "ICP1";
    if (starts("INP\0", 4)) return "INP0";
    if (starts("INP\1", 4)) return "INP1";
    if (starts("mtxs", 4)) return "mtxs";
    return "other";
}

}  // namespace

ObbArchive::~ObbArchive() { Close(); }

void ObbArchive::Close() {
    std::lock_guard<std::mutex> g(lock_);
    if (file_) {
        std::fclose(file_);
        file_ = nullptr;
    }
    file_size_ = 0;
    block_offsets_.clear();
    entries_.clear();
    index_.clear();
}

bool ObbArchive::Fail(std::string *error, const std::string &msg) {
    if (error) *error = msg;
    Close();
    return false;
}

bool ObbArchive::ReadAt(uint64_t offset, void *dst, size_t size) const {
    if (!file_ || offset > file_size_ || size > file_size_ - offset) return false;
    if (offset > static_cast<uint64_t>(LONG_MAX)) return false;  // see Open()
    std::lock_guard<std::mutex> g(lock_);
    if (std::fseek(file_, static_cast<long>(offset), SEEK_SET) != 0) return false;
    return std::fread(dst, 1, size, file_) == size;
}

// PARITY: ENHANCEMENT test tooling (T19, M148): FFD_FILE_LOG=<file> appends every file the game opens (ReadWholeFile, main.obb), to
// find what the PC folder really needs (tools/win/folder_clean.py).
void NoteFileOpened(const std::string &path) {
    static std::mutex m;
    static std::FILE *const log = std::getenv("FFD_FILE_LOG") ? std::fopen(std::getenv("FFD_FILE_LOG"), "a") : nullptr;
    if (!log) return;
    std::lock_guard<std::mutex> lock(m);
    std::fprintf(log, "%s\n", path.c_str());
    std::fflush(log);
}

bool ObbArchive::Open(const std::string &path, std::string *error) {
    Close();
#if defined(__ANDROID__)
    file_ = platform::OpenRead(path);  // (inside the APK)
#else
    file_ = std::fopen(path.c_str(), "rb");  // (the parity harnesses link this file without the platform layer)
#endif
    if (!file_) return Fail(error, "cannot open " + path);
    NoteFileOpened(path);
    std::setvbuf(file_, nullptr, _IOFBF, 256 * 1024);

    if (std::fseek(file_, 0, SEEK_END) != 0) return Fail(error, "seek failed");
    const long end = std::ftell(file_);
    // `long` is 32-bit on Windows; the v1.2.0 pack is ~200 MB, well inside it.
    if (end < 16) return Fail(error, "file too small or larger than 2 GiB");
    file_size_ = static_cast<uint64_t>(end);

    uint8_t head[12];
    if (!ReadAt(0, head, sizeof(head))) return Fail(error, "short read on header");
    if (std::memcmp(head, kMagic, 4) != 0) return Fail(error, "bad magic (expected plain \"FFDL\")");
    const uint32_t data_end = LoadU32Xor(head + 4);
    const uint32_t count = LoadU32Xor(head + 8);
    if (count < 2 || count > kMaxBlocks) return Fail(error, "implausible block count " + std::to_string(count));
    if (data_end > file_size_) return Fail(error, "data_end past EOF");

    std::vector<uint8_t> table((static_cast<size_t>(count) + 1) * 4);
    if (!ReadAt(12, table.data(), table.size())) return Fail(error, "short read on block table");
    block_offsets_.resize(count + 1);
    const uint64_t table_end = 12 + table.size();
    for (uint32_t i = 0; i <= count; ++i) {
        block_offsets_[i] = LoadU32Xor(&table[i * 4]);
        if (i > 0 && block_offsets_[i] < block_offsets_[i - 1] + 4)
            return Fail(error, "block table not ascending at " + std::to_string(i));
    }
    if (block_offsets_[0] < table_end) return Fail(error, "block 0 overlaps header");
    if (block_offsets_[count] != data_end) return Fail(error, "block table end != data_end");

    // Every block starts with an XORed "FFDL".
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t m[4];
        if (!ReadAt(block_offsets_[i], m, 4)) return Fail(error, "short read on block magic");
        Decode(m, 4);
        if (std::memcmp(m, kMagic, 4) != 0) return Fail(error, "bad magic in block " + std::to_string(i));
    }

    // Directory (block 0).
    const size_t dir_size = block_offsets_[1] - block_offsets_[0];
    if (dir_size < kDirHeaderSize) return Fail(error, "directory block too small");
    std::vector<uint8_t> dir(dir_size);
    if (!ReadAt(block_offsets_[0], dir.data(), dir.size())) return Fail(error, "short read on directory");
    Decode(dir.data(), dir.size());

    const uint32_t tag = LoadU32(&dir[4]);
    const uint32_t names_off = LoadU32(&dir[8]);
    const uint32_t body_size = LoadU32(&dir[12]);
    const uint32_t n = LoadU32(&dir[16]);
    if (tag != kDirHeaderTag) return Fail(error, "unexpected directory tag " + std::to_string(tag));
    if (body_size != dir_size - 4) return Fail(error, "directory body size mismatch");
    if (n > kMaxEntries || kDirHeaderSize + static_cast<uint64_t>(n) * kDirEntrySize > names_off ||
        names_off > dir_size)
        return Fail(error, "directory entry table out of bounds");

    entries_.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t *r = &dir[kDirHeaderSize + static_cast<size_t>(i) * kDirEntrySize];
        const uint32_t name_rel = LoadU32(r);
        const uint32_t size = LoadU32(r + 4);
        const uint32_t size_dup = LoadU32(r + 8);
        const uint32_t block = LoadU32(r + 12);
        const uint64_t off = LoadU64(r + 16);
        const std::string where = "entry " + std::to_string(i);

        const uint64_t name_pos = static_cast<uint64_t>(names_off) + name_rel;
        if (name_pos >= dir_size) return Fail(error, where + ": name offset out of bounds");
        const size_t len = dir[name_pos];
        if (len == 0 || name_pos + 1 + len >= dir_size || dir[name_pos + 1 + len] != 0)
            return Fail(error, where + ": malformed name");
        ObbEntry e;
        e.name.assign(reinterpret_cast<const char *>(&dir[name_pos + 1]), len);

        if (size != size_dup)
            return Fail(error, where + " (" + e.name + "): packed size != size; compression not supported");
        if (block == 0 || block >= count) return Fail(error, where + " (" + e.name + "): bad block index");
        const uint64_t bsize = block_offsets_[block + 1] - block_offsets_[block];
        if (off < 4 || off > bsize || size > bsize - off)
            return Fail(error, where + " (" + e.name + "): data out of block bounds");

        e.size = size;
        e.block = block;
        e.block_offset = off;
        e.file_offset = block_offsets_[block] + off;
        if (!index_.emplace(e.name, entries_.size()).second)
            return Fail(error, where + ": duplicate name " + e.name);
        entries_.push_back(std::move(e));
    }
    return true;
}

const ObbEntry *ObbArchive::Find(std::string_view name) const {
    auto it = index_.find(std::string(name));
    return it == index_.end() ? nullptr : &entries_[it->second];
}

bool ObbArchive::Read(const ObbEntry &entry, std::vector<uint8_t> *out) const {
    out->resize(entry.size);
    if (entry.size == 0) return true;
    if (!ReadAt(entry.file_offset, out->data(), entry.size)) {
        out->clear();
        return false;
    }
    Decode(out->data(), out->size());
    return true;
}

bool ObbArchive::Read(std::string_view name, std::vector<uint8_t> *out) const {
    const ObbEntry *e = Find(name);
    return e && Read(*e, out);
}

bool ObbArchive::ReadRaw(uint64_t offset, size_t length, std::vector<uint8_t> *out) const {
    out->clear();
    if (!file_ || offset > file_size_) return false;
    if (length > file_size_ - offset) length = static_cast<size_t>(file_size_ - offset);
    out->resize(length);
    if (length && !ReadAt(offset, out->data(), length)) {
        out->clear();
        return false;
    }
    return true;
}

bool ObbArchive::VerifyAll(ObbVerifyReport *report, const EntryCheck &check) const {
    ObbVerifyReport r;
    std::vector<uint8_t> buf;
    for (const ObbEntry &e : entries_) {
        bool ok = Read(e, &buf);
        const std::string sig = ok ? Signature(buf) : "unreadable";
        if (ok && sig == "PNG") ok = PngIsWellFormed(buf);
        // Ogg page header: version 0 and a sane segment count.
        if (ok && sig == "OggS") ok = buf.size() >= 27 && buf[4] == 0;
        // ICP and INP both carry a PNG: after the 12-byte ICP header, or the
        // 4-byte INP tag (render/icp_image.h).
        if (ok && (sig == "ICP0" || sig == "ICP1" || sig == "INP0" || sig == "INP1")) {
            const size_t skip = sig[1] == 'C' ? 12 : 4;
            ok = buf.size() > skip &&
                 PngIsWellFormed(std::vector<uint8_t>(buf.begin() + static_cast<long>(skip), buf.end()));
        }
        std::string why;
        if (ok && check && !check(e, sig, buf, &why)) {
            ok = false;
            std::fprintf(stderr, "obb verify: %s: %s\n", e.name.c_str(), why.c_str());
        }
        if (!ok) {
            ++r.failures;
            std::fprintf(stderr, "obb verify: %s (%s) failed\n", e.name.c_str(), sig.c_str());
        }
        ++r.signatures[sig];
        ++r.entries_read;
        r.bytes_read += buf.size();
    }
    if (report) *report = r;
    return r.failures == 0;
}

}  // namespace ffd::fs
