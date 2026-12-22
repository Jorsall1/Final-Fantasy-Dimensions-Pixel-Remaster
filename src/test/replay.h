// replay.h -- deterministic input scripts for the automated test loop
// (--replay <script.txt>). Each frame, main.cpp feeds the script's actions for
// that frame into the same path as live platform events.
//
// Script format, one action per line, '#' starts a comment:
//
//   <frame> key <name> down|up        logical key (up, down, left, right,
//                                     confirm, cancel, menu, start)
//   <frame> press <name> [hold]       down at <frame>, up at <frame>+hold (default 2)
//   <frame> touch down|move|up <x> <y>   touch index 0, drawable pixels
//   <frame> escape                    the Esc key: borderless fullscreen <-> window
//   <frame> type <text>               typed characters (one Text event each;
//                                     '_' types a space)
//   <frame> screenshot <path.png>     capture after this frame renders
//   <frame> quit                      exit after this frame (status 0)
//
// Frames are 0-based render-loop iterations.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "platform/platform.h"

namespace ffd::test {

struct ReplayAction {
    enum class Kind : uint8_t { Input, Screenshot, Quit };
    uint64_t frame = 0;
    Kind kind = Kind::Input;
    platform::Event event;  // Kind::Input
    std::string path;       // Kind::Screenshot
};

class ReplayScript {
public:
    // Parse a script file. On error returns false with "file:line: message".
    bool Load(const std::string &path, std::string *error);
    bool Parse(const std::string &text, const std::string &source_name, std::string *error);

    // Actions scheduled for `frame`, in script order (stable).
    void ActionsFor(uint64_t frame, std::vector<ReplayAction> *out) const;

    // Last frame that has an action (0 if empty).
    uint64_t last_frame() const { return last_frame_; }
    size_t size() const { return actions_.size(); }

private:
    std::vector<ReplayAction> actions_;  // sorted by frame
    uint64_t last_frame_ = 0;
};

}  // namespace ffd::test
