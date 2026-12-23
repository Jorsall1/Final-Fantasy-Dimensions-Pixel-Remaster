// saves_android.cpp -- see saves_android.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM the Android version's save files
//
// The rules (PLAN.md, A3):
// - A file is never changed in place: written under a new name, read back, the old one copied to save.bin.previous, then swapped.
// - sync.txt (beside the app's own copy) holds the check number of the content both places last had. So it is known which of the two
//   changed since: only the app's own (played without access) -> it goes to the folder; only the folder's (a file copied in from
//   the PC, a newer installation) -> it is taken, older or not; both -> the one that came last.
// - Whatever loses goes to "backups" with its date first; if that fails, nothing is replaced.
// - An empty or broken file never replaces a used one.

#include "platform/saves_android.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <future>

#include "platform/platform.h"

namespace ffd::platform::saves {

void (*g_step)() = nullptr;

namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t kFile = 260000, kSlot0 = 0x80, kSlot = 0x3b5c;  // (game/save_bin.h)

struct Sync {
    unsigned long long hash = 0;  // the content both places last had (0: never)
    long long time = 0;           // when the app's own copy was last written
    int foreign = 0;              // the folder got another file while the game ran: it is taken at the next start
};
Sync g_sync;
bool g_started = false, g_linked = false;
std::string g_own, g_folder, g_session;  // with trailing separators; the session's own backup while a foreign file waits

void Step() {
    if (g_step) g_step();
}

unsigned long long Hash(const Bytes &b) {
    unsigned long long h = 1469598103934665603ull;
    for (const uint8_t c : b) h = (h ^ c) * 1099511628211ull;
    return h ? h : 1;
}

Bytes Read(const std::string &path) {
    Bytes b;
    if (std::FILE *f = std::fopen(path.c_str(), "rb")) {
        b.resize(kFile + 1);  // (one more: a longer file shows)
        b.resize(std::fread(b.data(), 1, b.size(), f));
        std::fclose(f);
    }
    return b;
}

bool Exists(const std::string &path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0;
}

// Under a new name, onto the disk, read back, then in place of `path`. `force` false: Android puts it onto the disk when it likes (what is
// only a second copy: forcing takes most of the time a save needs).
bool Put(const std::string &path, const Bytes &b, bool force = true) {
    const std::string tmp = path + ".new";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < b.size()) {
        const ssize_t n = write(fd, b.data() + done, b.size() - done);
        if (n <= 0) break;
        done += static_cast<size_t>(n);
        Step();
    }
    const bool synced = !force || fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    Step();
    if (done != b.size() || !synced || !closed || Read(tmp) != b || std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    Step();
    return true;
}

// save.bin of `dir`, the one before kept as save.bin.previous (a broken or empty one does not push out a good one).
bool Replace(const std::string &dir, const Bytes &b) {
    const std::string path = dir + "save.bin";
    const Bytes was = Read(path);
    if (was == b) return true;
    if (!MakeDirs(dir)) return false;
    if (Grade(was) >= 2 && !Put(path + ".previous", was, false)) return false;
    return Put(path, b);
}

std::string BackupName(const char *what) {
    const std::string dir = (g_linked ? g_folder : g_own) + "backups/";
    if (!MakeDirs(dir)) return "";
    char date[48] = "";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *t = std::localtime(&now)) std::strftime(date, sizeof date, "%Y-%m-%d %H-%M-%S", t);
    std::string path = dir + "save " + date + what + ".bin";
    for (int i = 2; Exists(path); ++i) path = dir + "save " + date + what + " (" + std::to_string(i) + ").bin";
    return path;
}

// A replaced file into "backups". An empty or missing one needs none.
bool Keep(const Bytes &b, const char *what) {
    if (b.empty() || Grade(b) == 1) return true;
    const std::string path = BackupName(what);
    const bool ok = !path.empty() && Put(path, b);
    std::printf("save: the other file is %s%s\n", ok ? "kept in backups:" : "NOT kept, nothing is replaced", ok ? path.substr(path.rfind('/')).c_str() : "");
    return ok;
}

void ReadSync() {
    g_sync = Sync{};
    if (std::FILE *f = std::fopen((g_own + "sync.txt").c_str(), "r")) {
        if (std::fscanf(f, "content %llx\nsaved %lld\nforeign %d", &g_sync.hash, &g_sync.time, &g_sync.foreign) != 3) g_sync = Sync{};
        std::fclose(f);
    }
    struct stat st{};
    if (!g_sync.time && stat((g_own + "save.bin").c_str(), &st) == 0) g_sync.time = st.st_mtime;
}

void WriteSync() {
    char t[96];
    const int n = std::snprintf(t, sizeof t, "content %llx\nsaved %lld\nforeign %d\n", g_sync.hash, g_sync.time, g_sync.foreign);
    MakeDirs(g_own);
    if (!Put(g_own + "sync.txt", Bytes(t, t + n), false)) std::printf("save: cannot write sync.txt\n");
}

// Which copy goes on: true = the folder's.
bool FolderWins(const Bytes &own, const Bytes &dir, const char **why) {
    const int a = Grade(own), b = Grade(dir);
    if (a != b && (a < 3 || b < 3)) return *why = "the other one is empty, broken or missing", b > a;
    if (a < 3) return *why = "neither is whole", false;
    const unsigned long long ha = Hash(own), hb = Hash(dir);
    if (g_sync.hash && hb == g_sync.hash) return *why = "played without the folder", false;
    if (g_sync.hash && (ha == g_sync.hash || g_sync.foreign)) return *why = "a file was put into the folder", true;
    struct stat st{};
    const bool there = stat((g_folder + "save.bin").c_str(), &st) == 0;
    *why = "it is the newer one";  // (ctime: when it came to this place, whatever date the file itself carries)
    return there && static_cast<long long>(st.st_ctime) > g_sync.time;
}

long long Since(std::chrono::steady_clock::time_point t0) {
    return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
}

// The folder's part of a save, beside the game (Android's shared storage takes 50 to 300 ms: the picture would stand still). Nothing else
// touches the state meanwhile: every other function waits for it first. Killed in the middle: only the app's own copy is new, and the
// next start brings it here.
std::future<void> g_job;
void ToFolder(const Bytes &b, bool known) {
    const auto t0 = std::chrono::steady_clock::now();
    const Bytes dir = Read(g_folder + "save.bin");
    const bool foreign = !dir.empty() && dir != b && Hash(dir) != g_sync.hash;
    bool put = known || Grade(b) != 1 || Grade(dir) < 2;  // (never a new empty file over a used one)
    if (foreign && Grade(dir) == 3) {
        // A file was copied in while the game ran: it waits for the next start, this session's saves go beside it.
        if (g_session.empty()) g_session = BackupName(" this device");
        if (!g_sync.foreign) std::printf("save: another save.bin is in the folder: taken at the next start\n");
        g_sync.foreign = 1;
        if (g_session.empty() || !Put(g_session, b)) std::printf("save: cannot write to the folder\n");
        put = false;
    } else if (foreign && !Keep(dir, " unreadable")) {
        put = false;
    }
    if (put) {
        if (Replace(g_folder, b)) g_sync.hash = Hash(b), g_sync.foreign = 0;
        else std::printf("save: cannot write to the folder\n");
    }
    WriteSync();
    std::printf("save: the folder's copy after %lld ms\n", Since(t0));
}

}  // namespace

// PARITY: PLATFORM is this a save.bin (size, mark, each used slot's sum: GetGameData @ 0x3f149c)
int Grade(const Bytes &b) {
    if (b.size() != kFile || std::memcmp(b.data(), "FJ00", 4) != 0) return 0;
    if (b[5] != 3) return 1;
    int good = 0, bad = 0;
    for (size_t i = 0; i < 16; ++i) {  // (slot 15, the quick save, starts with a slot's image)
        const uint8_t *s = b.data() + kSlot0 + i * kSlot;
        if (s[0] == 0) continue;
        unsigned sum = 0;
        for (size_t k = 0; k + 1 < kSlot; ++k) sum += s[k];
        ++(s[0] == 3 && s[kSlot - 1] == (sum & 0xff) ? good : bad);
    }
    if (bad) return good ? 2 : 0;
    return good ? 3 : 1;
}

bool IsSave(const std::string &path) {
    static const std::string own = GetSaveDir() + "save.bin";
    return path == own;
}

void Start() {
    if (g_started) return;
    g_started = true;
    g_own = GetSaveDir();
    const char *f = std::getenv("FFD_SAVE_FOLDER");
    g_folder = f ? f : "";
    if (!g_folder.empty() && g_folder.back() != '/') g_folder += '/';
    ReadSync();
    g_linked = !g_folder.empty() && MakeDirs(g_folder);
    if (!g_linked) {
        std::printf("save: only the app's own copy (%s)\n", g_folder.empty() ? "no access to the folder" : "the folder cannot be made");
        if (Grade(Read(g_own + "save.bin")) == 0)
            if (const Bytes p = Read(g_own + "save.bin.previous"); Grade(p) == 3) Replace(g_own, p);
        return;
    }
    const Bytes own = Read(g_own + "save.bin"), dir = Read(g_folder + "save.bin");
    if (own == dir && Grade(own) > 0) {
        std::printf("save: both copies are the same\n");
        if (g_sync.hash != Hash(own) || g_sync.foreign) g_sync.hash = Hash(own), g_sync.foreign = 0, WriteSync();
        return;
    }
    const char *why = "";
    bool folder = FolderWins(own, dir, &why);
    Bytes use = folder ? dir : own;
    if (Grade(use) == 0) {  // (neither is a save.bin: the last good one of either place)
        for (const std::string &d : {g_folder, g_own})
            if (const Bytes p = Read(d + "save.bin.previous"); Grade(p) == 3) {
                use = p, why = "the one before it: both are broken or missing";
                break;
            }
        if (Grade(use) == 0) {
            if (!Keep(own, " unreadable") || !Keep(dir, " unreadable")) g_linked = false;
            std::printf("save: no save yet\n");  // (the game makes a new save.bin, in both places)
            g_sync.hash = Hash(dir);
            return;
        }
    }
    const char *const what = Grade(folder ? own : dir) == 0 ? " unreadable" : "";
    if ((own != use && !Keep(own, what)) || (dir != use && !Keep(dir, what)) || !Replace(g_own, use)) {
        g_linked = false;  // (as it was; tried again at the next start)
        std::printf("save: the two copies differ and stay as they are\n");
        return;
    }
    std::printf("save: %s copy is taken (%s)\n", folder ? "the folder's" : "the app's own", why);
    if (folder) g_sync.time = std::time(nullptr);
    g_sync.hash = Hash(dir), g_sync.foreign = 0;  // (seen and kept: no longer another's file, should the next step fail)
    if (Replace(g_folder, use)) g_sync.hash = Hash(use);
    else std::printf("save: cannot write to the folder\n");
    WriteSync();
}

bool Write(const Bytes &b) {
    Start();
    Finish();
    const auto t0 = std::chrono::steady_clock::now();
    const bool known = Grade(Read(g_own + "save.bin")) > 0;
    if (!Replace(g_own, b)) return false;
    g_sync.time = std::time(nullptr);
    if (g_linked) g_job = std::async(std::launch::async, ToFolder, b, known);
    else WriteSync();
    std::printf("save: written in %lld ms\n", Since(t0));
    return true;
}

void Finish() {
    if (g_job.valid()) g_job.get();
}

}  // namespace ffd::platform::saves
