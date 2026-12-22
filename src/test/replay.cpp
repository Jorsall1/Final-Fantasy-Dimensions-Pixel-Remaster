// replay.cpp -- see replay.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "test/replay.h"

#include <algorithm>
#include <sstream>

#include "fs/raw_resource.h"

namespace ffd::test {

namespace {

bool ParseU64(const std::string &s, uint64_t *out) {
    if (s.empty() || s.size() > 18) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    *out = v;
    return true;
}

bool ParseInt(const std::string &s, int *out) {
    uint64_t v = 0;
    const bool neg = !s.empty() && s[0] == '-';
    if (!ParseU64(neg ? s.substr(1) : s, &v) || v > 1000000) return false;
    *out = neg ? -static_cast<int>(v) : static_cast<int>(v);
    return true;
}

}  // namespace

bool ReplayScript::Load(const std::string &path, std::string *error) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadWholeFile(path, &bytes)) {
        if (error) *error = "cannot read replay script " + path;
        return false;
    }
    return Parse(std::string(bytes.begin(), bytes.end()), path, error);
}

bool ReplayScript::Parse(const std::string &text, const std::string &source_name, std::string *error) {
    actions_.clear();
    last_frame_ = 0;
    std::istringstream in(text);
    std::string line;
    int line_no = 0;
    auto fail = [&](const std::string &msg) {
        if (error) *error = source_name + ":" + std::to_string(line_no) + ": " + msg;
        actions_.clear();
        return false;
    };

    while (std::getline(in, line)) {
        ++line_no;
        if (const auto hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        std::istringstream ls(line);
        std::vector<std::string> tok;
        for (std::string t; ls >> t;) tok.push_back(t);
        if (tok.empty()) continue;

        ReplayAction a;
        if (!ParseU64(tok[0], &a.frame)) return fail("expected frame number, got '" + tok[0] + "'");
        if (tok.size() < 2) return fail("missing command");
        const std::string &cmd = tok[1];

        if (cmd == "key" || cmd == "press") {
            if (tok.size() < 3) return fail(cmd + ": missing key name");
            platform::Key key;
            if (!platform::KeyFromName(tok[2], &key)) return fail("unknown key '" + tok[2] + "'");
            a.event.key = key;
            if (cmd == "key") {
                if (tok.size() != 4 || (tok[3] != "down" && tok[3] != "up"))
                    return fail("key: expected 'down' or 'up'");
                a.event.type = tok[3] == "down" ? platform::EventType::KeyDown : platform::EventType::KeyUp;
                actions_.push_back(a);
            } else {
                uint64_t hold = 2;
                if (tok.size() == 4 && (!ParseU64(tok[3], &hold) || hold == 0))
                    return fail("press: hold must be a positive frame count");
                if (tok.size() > 4) return fail("press: too many arguments");
                a.event.type = platform::EventType::KeyDown;
                actions_.push_back(a);
                a.frame += hold;
                a.event.type = platform::EventType::KeyUp;
                actions_.push_back(a);
            }
        } else if (cmd == "touch") {
            if (tok.size() != 5) return fail("touch: expected 'touch down|move|up <x> <y>'");
            if (tok[2] == "down") a.event.type = platform::EventType::TouchDown;
            else if (tok[2] == "move") a.event.type = platform::EventType::TouchMove;
            else if (tok[2] == "up") a.event.type = platform::EventType::TouchUp;
            else return fail("touch: phase must be down, move or up");
            if (!ParseInt(tok[3], &a.event.x) || !ParseInt(tok[4], &a.event.y))
                return fail("touch: bad coordinates");
            actions_.push_back(a);
        } else if (cmd == "screenshot") {
            if (tok.size() != 3) return fail("screenshot: expected one path");
            a.kind = ReplayAction::Kind::Screenshot;
            a.path = tok[2];
            actions_.push_back(a);
        } else if (cmd == "escape") {
            // The keyboard Esc key: fullscreen <-> windowed (never menu Cancel).
            if (tok.size() != 2) return fail("escape takes no arguments");
            a.event.type = platform::EventType::ToggleFullscreen;
            actions_.push_back(a);
        } else if (cmd == "type") {
            if (tok.size() != 3) return fail("type takes one word (use _ for a space)");
            for (char c : tok[2]) {
                a.event = {};
                a.event.type = platform::EventType::Text;
                a.event.ch = c == '_' ? ' ' : static_cast<unsigned char>(c);
                actions_.push_back(a);
            }
        } else if (cmd == "quit") {
            if (tok.size() != 2) return fail("quit takes no arguments");
            a.kind = ReplayAction::Kind::Quit;
            actions_.push_back(a);
        } else {
            return fail("unknown command '" + cmd + "'");
        }
    }

    std::stable_sort(actions_.begin(), actions_.end(),
                     [](const ReplayAction &x, const ReplayAction &y) { return x.frame < y.frame; });
    if (!actions_.empty()) last_frame_ = actions_.back().frame;
    return true;
}

void ReplayScript::ActionsFor(uint64_t frame, std::vector<ReplayAction> *out) const {
    out->clear();
    auto it = std::lower_bound(actions_.begin(), actions_.end(), frame,
                               [](const ReplayAction &a, uint64_t f) { return a.frame < f; });
    for (; it != actions_.end() && it->frame == frame; ++it) out->push_back(*it);
}

}  // namespace ffd::test
