// lang_es.cpp -- Spanish (PHASE4.md, 1.0.3): the original has no Spanish, so its logic keeps reading English (GameClass+0xc = 1) and the English
// column of the text files is replaced as they are read. English itself never passes through here.
//
// This software may be modified and distributed under the terms of the MIT license. (The translation: see lang_es_texts.inc.)
//
// PARITY-FILE: ENHANCEMENT the languages of the port's own texts

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <tuple>

#include "fs/rom_loaders.h"
#include "game/lang.h"

namespace ffd::game::lang {

namespace {

struct Text {
    int16_t table, message, field;
    uint32_t crc;  // of the English text it stands for
    const char *text;
};
const Text kTexts[] = {  // (sorted by table, message, field)
#include "game/lang_es_texts.inc"
};

// PARITY: ENHANCEMENT CRC-32 (zlib's)
uint32_t Crc(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0u);
    }
    return ~c;
}
// PARITY: ENHANCEMENT lookup
const Text *Find(int table, int message, int field) {
    const auto key = std::make_tuple(table, message, field);
    const Text *t = std::lower_bound(std::begin(kTexts), std::end(kTexts), key,
                                     [](const Text &a, const auto &k) { return std::make_tuple(int{a.table}, int{a.message}, int{a.field}) < k; });
    return t != std::end(kTexts) && std::make_tuple(int{t->table}, int{t->message}, int{t->field}) == key ? t : nullptr;
}
// One table (s16 BE count, then count x 6 languages x fields records {u16 BE length, UTF-8, 0}) copied with the Spanish texts in the English
// column. 0: malformed; else where it ends in `d`.
// PARITY: ENHANCEMENT the text files' format (fs/message_table.h)
size_t Table(const std::vector<uint8_t> &d, size_t at, size_t end, int table, int fields, std::vector<uint8_t> *out) {
    if (at + 2 > end) return 0;
    const int count = static_cast<int16_t>(d[at] << 8 | d[at + 1]);
    out->insert(out->end(), {d[at], d[at + 1]});
    at += 2;
    for (int m = 0; m < count; ++m)
        for (int l = 0; l < fs::kLanguages; ++l)
            for (int f = 0; f < fields; ++f) {
                if (at + 2 > end) return 0;
                const size_t n = static_cast<size_t>(d[at] << 8 | d[at + 1]);
                if (at + 3 + n > end) return 0;
                const Text *t = l == static_cast<int>(fs::Language::English) ? Find(table, m, f) : nullptr;
                if (t && Crc(&d[at + 2], n) != t->crc) {
                    std::printf("text check: Spanish %d %d %d is not this text's\n", table, m, f);
                    t = nullptr;
                }
                if (t) {
                    const std::string_view s = t->text;
                    out->insert(out->end(), {static_cast<uint8_t>(s.size() >> 8), static_cast<uint8_t>(s.size())});
                    out->insert(out->end(), s.begin(), s.end());
                    out->push_back(0);
                } else {
                    out->insert(out->end(), d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + 3 + n));
                }
                at += 3 + n;
            }
    return at;
}

}  // namespace

// PARITY: ENHANCEMENT the Spanish texts in the data's format
void ToSpanish(const std::string &file, std::vector<uint8_t> *bytes) {
    const std::vector<uint8_t> &d = *bytes;
    std::vector<uint8_t> out;
    if (file.compare(0, 3, "msg") == 0) {
        const size_t end = Table(d, 0, d.size(), 100 + std::atoi(file.c_str() + 3), 2, &out);
        if (!end) return;
        out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(end), d.end());
        *bytes = std::move(out);
        return;
    }
    if (file != "system_message.dat" || d.size() < 4) return;
    const auto u32 = [&](size_t at) { return static_cast<size_t>(d[at] | d[at + 1] << 8 | d[at + 2] << 16) | static_cast<size_t>(d[at + 3]) << 24; };
    const size_t n = u32(0);
    if (n == 0 || n > 4096 || d.size() < 4 + n * 4) return;
    out.assign(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(4 + n * 4));
    const size_t first = u32(4);
    if (first < out.size() || first > d.size()) return;
    out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(out.size()), d.begin() + static_cast<std::ptrdiff_t>(first));
    for (size_t t = 0; t < n; ++t) {
        const size_t lo = u32(4 + t * 4), hi = t + 1 < n ? u32(8 + t * 4) : d.size();
        if (lo > hi || hi > d.size()) return;
        const size_t to = out.size();
        for (size_t k = 0; k < 4; ++k) out[4 + t * 4 + k] = static_cast<uint8_t>(to >> (8 * k));
        size_t end = lo;
        for (const fs::SystemTable &st : fs::kSystemTable)
            if (static_cast<size_t>(st.table) == t && lo < hi && !(end = Table(d, lo, hi, st.table, st.fields, &out))) return;
        out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(end), d.begin() + static_cast<std::ptrdiff_t>(hi));
    }
    *bytes = std::move(out);
}

// PARITY: ENHANCEMENT accessor
const char *SpanishName(int member) {
    const Text *t = Find(4, member, 0);
    return t ? t->text : nullptr;
}

}  // namespace ffd::game::lang
