// event_data.cpp -- see event_data.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER storage around the VERIFIED loaders (fs/rom_loaders.cpp)

#include "fs/event_data.h"

#include "fs/rom_loaders.h"

#include <cstring>

namespace ffd::fs {

namespace {

// PARITY: GLUE-ADAPTER error text
bool Fail(std::string *error, const std::string &why) {
    if (error) *error = why;
    return false;
}

constexpr const char *kBootNames[] = {"call_only", "select",           "active_hit",      "passive_hit",    "auto",
                                      "parallel",  "range_in_trigger", "range_in_always", "range_in_select"};

}  // namespace

// PARITY: VERIFIED FieldClass::GetBootConditionName @ 0x3d0788..0x3d07b0 (emu_leaf): debug names
const char *BootConditionName(int boot) {
    return boot >= 0 && boot < static_cast<int>(sizeof(kBootNames) / sizeof(kBootNames[0])) ? kBootNames[boot]
                                                                                             : "empty";
}

// PARITY: GLUE-ADAPTER the VERIFIED LoadMapEvents (LoadCommonEvent / LoadEventData, emu_load) into the port's records
bool ParseMapEvents(const std::vector<uint8_t> &map, std::vector<EventData> *out, std::string *error) {
    out->clear();
    std::vector<RomEvent> ev;
    size_t end = 0;
    if (!LoadMapEvents(map.data(), map.size(), &ev, &end)) return Fail(error, "events: truncated");
    if (end != map.size())
        return Fail(error, "events: " + std::to_string(map.size() - end) + " unread bytes after " + std::to_string(ev.size()) +
                               " events");
    out->resize(ev.size());
    for (size_t i = 0; i < ev.size(); ++i) {
        std::memcpy((*out)[i].hdr.data(), ev[i].header, kEventHeaderSize);
        for (const auto &l : ev[i].line) (*out)[i].lines.emplace_back(l.first, l.first + l.second);
    }
    return true;
}

// PARITY: GLUE-ADAPTER the VERIFIED ReadStoryMessageData (emu_load) for every language
bool ScriptMessages::Parse(const std::vector<uint8_t> &b, std::string *error) {
    records_.clear();
    for (int32_t lang = 0; lang < kTextLanguages; ++lang) {
        StoryMessages m;
        if (!ReadStoryMessageData(b.data(), b.size(), lang, &m)) {
            records_.clear();
            return Fail(error, "msg: truncated");
        }
        records_.resize(m.text.size() * static_cast<size_t>(kLanguages) * 2);
        for (size_t i = 0; i < m.text.size(); ++i) {
            const size_t at = (i * static_cast<size_t>(kLanguages) + static_cast<size_t>(lang)) * 2;
            records_[at] = std::string(m.text[i]);
            records_[at + 1] = std::string(m.speaker[i]);
        }
    }
    return true;
}

// PARITY: GLUE-ADAPTER record lookup
std::string_view ScriptMessages::Get(int id, Language lang, int which) const {
    if (id < 0) return {};
    const size_t idx = (static_cast<size_t>(id) * kLanguages + static_cast<size_t>(lang)) * 2 + static_cast<size_t>(which);
    return idx < records_.size() ? std::string_view(records_[idx]) : std::string_view();
}

}  // namespace ffd::fs
