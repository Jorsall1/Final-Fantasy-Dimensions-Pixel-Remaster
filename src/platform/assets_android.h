// assets_android.h -- the game's files inside the APK, read in place. A path that starts with "assets/" means the APK's entry of
// that name (the PC folder's own paths); every other path is an ordinary file (saves, config.ini, test files).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdio>
#include <string>

namespace ffd::platform::apk {

bool IsAsset(const std::string &path);
bool FileExists(const std::string &path);
bool DirExists(const std::string &path);
std::FILE *Open(const std::string &path);  // nullptr: no such file

}  // namespace ffd::platform::apk
