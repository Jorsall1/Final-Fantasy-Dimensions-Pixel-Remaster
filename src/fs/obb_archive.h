// obb_archive.h -- reader for the "FFDL" pack in orig/android/assets/main.obb.
//
// Layout (verified against the v1.2.0 file; see FUNCTION_MAP.md section 5.1):
//
//   File header (offset 0):
//     char  magic[4] = "FFDL"              -- plain, NOT XORed
//     u32   data_end                       -- XORed; == offsets[count]
//     u32   count                          -- XORed; number of blocks (80)
//     u32   offsets[count + 1]             -- XORed; absolute, last == data_end
//   Every byte after the 4-byte magic up to data_end is XORed with 0x14
//   (= sum of the ASCII digits "8162547865" & 0xFF, the value the engine gets
//   from GetFileCode / getResourceMask in both reference wrappers).
//   A 16-byte trailer follows data_end. Its meaning is unknown: it is not an
//   MD5 or CRC32 of either the raw or the decoded body.
//
//   Block i spans [offsets[i], offsets[i+1]) and starts with "FFDL" (XORed).
//   Block 0 is the directory:
//     char  magic[4] = "FFDL"
//     u32   header_tag    (16)
//     u32   names_offset  -- from block start
//     u32   body_size     -- block size - 4
//     u32   entry_count   (2533)
//     Entry entries[entry_count], 24 bytes each:
//       u32 name_offset   -- into the name table
//       u32 size
//       u32 size_dup      -- always == size in v1.2.0 (maybe "unpacked size")
//       u32 block         -- 1..count-1, the data block holding the file
//       u64 offset        -- from the data block's start (first file at 4)
//     Name table: u8 length, chars[length], NUL.
//   Blocks 1..count-1 hold the files back to back after their magic.
//
// Thread-safe for concurrent reads (the engine streams from worker threads,
// per tools/ffd_nx/source/obb.c).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ffd::fs {

struct ObbEntry {
    std::string name;
    uint32_t size = 0;
    uint32_t block = 0;
    uint64_t block_offset = 0;  // within the block
    uint64_t file_offset = 0;   // absolute, in main.obb
};

struct ObbVerifyReport {
    size_t entries_read = 0;
    uint64_t bytes_read = 0;
    size_t failures = 0;
    std::map<std::string, size_t> signatures;  // e.g. "PNG" -> 236
};

class ObbArchive {
public:
    static constexpr uint8_t kXorKey = 0x14;

    ObbArchive() = default;
    ~ObbArchive();
    ObbArchive(const ObbArchive &) = delete;
    ObbArchive &operator=(const ObbArchive &) = delete;

    // Parse header and directory. On failure returns false and sets *error.
    bool Open(const std::string &path, std::string *error);
    void Close();
    bool is_open() const { return file_ != nullptr; }

    uint64_t file_size() const { return file_size_; }
    size_t block_count() const { return block_offsets_.empty() ? 0 : block_offsets_.size() - 1; }
    const std::vector<ObbEntry> &entries() const { return entries_; }

    // Exact, case-sensitive name lookup ("SQUAREENIX.png"). nullptr if absent.
    const ObbEntry *Find(std::string_view name) const;

    // Read and XOR-decode one file.
    bool Read(const ObbEntry &entry, std::vector<uint8_t> *out) const;
    bool Read(std::string_view name, std::vector<uint8_t> *out) const;

    // Raw ranged read, undecoded: the engine's loadAsset(offset, length) JNI
    // callback (ffd_nx obb_read_range). Clamped at EOF.
    bool ReadRaw(uint64_t offset, size_t length, std::vector<uint8_t> *out) const;

    // Optional deep check for one decoded entry (e.g. a full ICP/INP texture
    // decode, supplied by the caller so fs/ stays independent of render/).
    // Return false and set *why to fail the entry.
    using EntryCheck = std::function<bool(const ObbEntry &entry, const std::string &signature,
                                          const std::vector<uint8_t> &data, std::string *why)>;

    // Read and decode every entry, classify by leading signature, and check
    // format-specific invariants (PNG IEND, Ogg page header, INP/ICP PNG
    // payload), then run `check` if given. Returns true if no entry failed.
    bool VerifyAll(ObbVerifyReport *report, const EntryCheck &check = {}) const;

    static void Decode(uint8_t *data, size_t size) {
        for (size_t i = 0; i < size; ++i) data[i] ^= kXorKey;
    }

private:
    bool ReadAt(uint64_t offset, void *dst, size_t size) const;
    bool Fail(std::string *error, const std::string &msg);

    std::FILE *file_ = nullptr;
    uint64_t file_size_ = 0;
    std::vector<uint32_t> block_offsets_;
    std::vector<ObbEntry> entries_;
    std::unordered_map<std::string, size_t> index_;
    mutable std::mutex lock_;
};

// FFD_FILE_LOG=<file>: note a file the game opened (test tooling, T19: tools/win/folder_clean.py).
void NoteFileOpened(const std::string &path);

}  // namespace ffd::fs
