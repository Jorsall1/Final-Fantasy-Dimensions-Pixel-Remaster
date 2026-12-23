// apk.h -- the builder's Android part: the ready-made app (android-files.pack) and the data of a finished game folder become one signed APK.
// Offline, no Java, no Android SDK. It only reads the game folder; an error here changes nothing of the PC version.
#pragma once
#include "core.h"

namespace bld {
// The app without the game's data: files.txt lists every file of the APK in its order (kind "app": in this pack, "data": in the game folder).
bool OpenAndroidPack(const std::wstring &path, Pack *p, std::wstring *why);

// The player's own signing key: one PEM file (private key and certificate), made once, never overwritten. Android only takes an update
// that is signed with the key of the installed app.
std::wstring KeyDir();                       // the profile's folder for it
std::wstring KeyFile(const std::wstring &dir);
bool HasKey(const std::wstring &dir);
// Takes a key from a backup. Another key already there: only with `replace`, and that one is kept under a dated name. *differs: it was refused for that.
bool ImportKey(const std::wstring &from, const std::wstring &dir, bool replace, bool *differs, std::wstring *why);
bool BackupKey(const std::wstring &dir, const std::wstring &to, std::wstring *why);  // never over another file

std::wstring ApkFor(const std::wstring &game);  // beside the game folder, with its name
// Writes <apk>.partial, signs it, reads everything back, then puts it in place. *new_key: a key was made for it.
bool BuildApk(const Pack &app, const std::wstring &game, const std::wstring &apk, const std::wstring &key_dir, const Progress &pr, bool *new_key, std::wstring *why);
}  // namespace bld
