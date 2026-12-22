// message_table.cpp -- see message_table.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER storage around the VERIFIED LoadMessageData_UTF8 / LoadMessageData's table list (emu_load)

#include "fs/message_table.h"

#include <cstdlib>

#include "fs/rom_loaders.h"

namespace ffd::fs {

namespace {

// PARITY: GLUE-ADAPTER byte reader
uint32_t ReadU32Le(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

}  // namespace

bool MessageTables::Parse(const std::vector<uint8_t> &d, std::string *error) {
    tables_.clear();
    auto fail = [&](const char *m) {
        if (error) *error = m;
        tables_.clear();
        return false;
    };
    if (d.size() < 4) return fail("message table: too small");
    const uint32_t n = ReadU32Le(d.data());
    if (n == 0 || n > 4096 || d.size() < 4 + static_cast<size_t>(n) * 4) return fail("message table: bad table count");
    std::vector<size_t> offs(n + 1);
    for (uint32_t i = 0; i < n; ++i) offs[i] = ReadU32Le(&d[4 + i * 4]);
    offs[n] = d.size();
    for (uint32_t i = 0; i < n; ++i) {
        if (offs[i] > offs[i + 1] || offs[i + 1] > d.size()) return fail("message table: offsets out of order");
    }
    tables_.resize(n);
    // The tables LoadMessageData reads, with its own record shapes; every language (message-major, then the language,
    // then the fields), so the language can change without a reload.
    for (const SystemTable &st : kSystemTable) {
        const size_t i = static_cast<size_t>(st.table);
        if (i >= n || offs[i] == offs[i + 1]) continue;
        auto &rec = tables_[i].records;
        for (int32_t lang = 0; lang < kTextLanguages; ++lang) {
            std::vector<std::string_view> v;
            if (!LoadMessageData_UTF8(d.data(), d.size(), static_cast<int32_t>(offs[i]), lang, st.fields, kTextLanguages, &v)) {
                rec.clear();
                break;
            }
            const size_t f = static_cast<size_t>(st.fields), l = static_cast<size_t>(lang);
            rec.resize(v.size() * kLanguages);
            for (size_t k = 0; k < v.size(); ++k) rec[(k / f * kLanguages + l) * f + k % f] = std::string(v[k]);
        }
    }
    if (tables_[0].records.empty()) return fail("message table: table 0 unreadable");
    return true;
}

// PARITY: GLUE-ADAPTER accessor
size_t MessageTables::message_count(size_t table) const {
    return table < tables_.size() ? tables_[table].records.size() / kLanguages : 0;
}

// PARITY: GLUE-ADAPTER record lookup
std::string_view ResumeQuestion(std::string_view text) {
    static const bool canary = std::getenv("FFD_RESUME_CANARY") != nullptr;
    if (canary) return text;
    if (const size_t line = text.rfind('\n'); line != std::string_view::npos) return text.substr(line + 1);
    const size_t dot = text.find(". ");
    return dot == std::string_view::npos ? text : text.substr(dot + 2);
}

std::string_view MessageTables::Get(size_t table, int message, Language lang) const {
    if (table >= tables_.size() || message < 0) return {};
    const size_t idx = static_cast<size_t>(message) * kLanguages + static_cast<size_t>(lang);
    const auto &r = tables_[table].records;
    return idx < r.size() ? std::string_view(r[idx]) : std::string_view();
}

// PARITY: GLUE-ADAPTER record lookup
std::string_view MessageTables::GetPair(size_t table, int message, Language lang, int field) const {
    if (table >= tables_.size() || message < 0) return {};
    const size_t idx = static_cast<size_t>(message) * kLanguages * 2 + static_cast<size_t>(lang) * 2 +
                       static_cast<size_t>(field & 1);
    const auto &r = tables_[table].records;
    return idx < r.size() ? std::string_view(r[idx]) : std::string_view();
}

std::string_view MessageTables::GetField(size_t table, int message, Language lang, int fields, int field) const {
    if (table >= tables_.size() || message < 0) return {};
    const size_t f = static_cast<size_t>(fields);
    const size_t idx = (static_cast<size_t>(message) * kLanguages + static_cast<size_t>(lang)) * f + static_cast<size_t>(field);
    const auto &r = tables_[table].records;
    return idx < r.size() ? std::string_view(r[idx]) : std::string_view();
}

// PARITY: PLATFORM language selection (Android: Java locale)
Language LanguageFromDat(const std::vector<uint8_t> &data) {
    if (data.empty() || data[0] >= kLanguages) return Language::English;
    return static_cast<Language>(data[0]);
}

}  // namespace ffd::fs
