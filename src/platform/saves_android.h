// saves_android.h -- the Android version's save.bin in two places: the app's own copy (GetSaveDir(), the one the game reads) and the
// folder in shared storage that outlives the app (FFD_SAVE_FOLDER, set by android/java SaveAccess when Android allows it).
// Plain C++ without Android's headers: android/test/saves_test.cpp runs it on the PC.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ffd::platform::saves {

// Is this path the app's own save.bin?
bool IsSave(const std::string &path);
// Before the first read or write: the two copies are compared, the right one goes to both places, the other one is kept.
void Start();
// A save of the game: to the app's own copy at once, then to the folder on a thread of its own. False only when the app's own copy could not be written.
bool Write(const std::vector<uint8_t> &bytes);
// Waits until the folder has its copy.
void Finish();

// 0: no save.bin at all, or not one; 1: no used slot; 2: some used slot is broken, another one good; 3: every used slot is good.
int Grade(const std::vector<uint8_t> &bytes);

extern void (*g_step)();  // tests: called between any two steps on the disk

}  // namespace ffd::platform::saves
