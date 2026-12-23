// saves_test.cpp -- src/platform/saves_android.cpp on the PC, each start of the app a process of its own (android/test/saves_test.sh).
// Arguments: a real save.bin with used slots, an empty folder to work in. FFD_SAVES_CANARY=1: a test that must fail.
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>

#include "platform/platform.h"
#include "platform/saves_android.h"

namespace fs = std::filesystem;
namespace sv = ffd::platform::saves;
using Bytes = std::vector<uint8_t>;

namespace ffd::platform {
std::string GetSaveDir() { return std::string(std::getenv("FFD_SAVE_DIR")) + "/"; }
bool MakeDirs(const std::string &p) { std::error_code e; fs::create_directories(p, e); return fs::is_directory(p, e); }
}  // namespace ffd::platform

namespace {
fs::path root, own, dir;
int bad = 0, count = 0, steps = 0, kill_at = -1;

Bytes Get(const fs::path &p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); }
void Set(const fs::path &p, const Bytes &b) { fs::create_directories(p.parent_path()); std::ofstream f(p, std::ios::binary | std::ios::trunc); f.write(reinterpret_cast<const char *>(b.data()), static_cast<std::streamsize>(b.size())); }
void Check(const char *what, bool ok) { ++count; if (!ok) ++bad; std::printf("%s %s\n", ok ? "ok   " : "FAIL ", what); }

// One start of the app in a process of its own; `access`: the folder may be used. Returns the exit status.
int Run(bool access, const std::function<void()> &play = [] {}, int stop = -1) {
    std::fflush(stdout);
    const pid_t p = fork();
    if (p == 0) {
        if (!std::getenv("FFD_SAVES_TALK")) (void)!std::freopen("/dev/null", "w", stdout);
        setenv("FFD_SAVE_DIR", own.c_str(), 1);
        if (access) setenv("FFD_SAVE_FOLDER", dir.c_str(), 1); else unsetenv("FFD_SAVE_FOLDER");
        kill_at = stop;
        sv::g_step = [] { if (steps++ == kill_at) _exit(9); };
        sv::Start();
        play();
        sv::Finish();
        std::fflush(stdout);
        _exit(kill_at >= 0 ? 0 : 7);
    }
    int st = 0;
    waitpid(p, &st, 0);
    return WEXITSTATUS(st);
}
std::function<void()> Save(const Bytes &b) { return [b] { sv::Write(b); }; }
void Fresh() { chmod(dir.c_str(), 0755); fs::remove_all(root / "w"); fs::create_directories(root / "w"); }
void Uninstall() { fs::remove_all(own); }
// Is this content anywhere in the folder?
bool Kept(const Bytes &b) {
    if (fs::exists(dir)) for (const auto &e : fs::recursive_directory_iterator(dir)) if (e.is_regular_file() && Get(e.path()) == b) return true;
    return false;
}
size_t Backups() { size_t n = 0; if (fs::exists(dir / "backups")) for (const auto &e : fs::directory_iterator(dir / "backups")) n += e.is_regular_file(); return n; }
bool Both(const Bytes &b) { return Get(own / "save.bin") == b && Get(dir / "save.bin") == b; }
Bytes Played(Bytes b, uint8_t v) {  // another valid save: a byte of the first used slot, its sum put right
    for (size_t s = 0x80; s + 0x3b5c <= b.size(); s += 0x3b5c)
        if (b[s] == 3) { b[s + 0x3b5b] = static_cast<uint8_t>(b[s + 0x3b5b] + v - b[s + 0x100]); b[s + 0x100] = v; break; }
    return b;
}
void SyncTime(long long t) {  // when the app's own copy was last written
    char l[3][64] = {}; std::FILE *f = std::fopen((own / "sync.txt").c_str(), "r");
    unsigned long long h = 0; long long was; int fo = 0;
    if (f) { (void)!std::fscanf(f, "content %llx\nsaved %lld\nforeign %d", &h, &was, &fo); std::fclose(f); }
    (void)l; f = std::fopen((own / "sync.txt").c_str(), "w"); std::fprintf(f, "content %llx\nsaved %lld\nforeign %d\n", h, t, fo); std::fclose(f);
}
}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    root = argv[2]; own = root / "w/app"; dir = root / "w/Documents/FFD Pixel Remaster";
    const Bytes pc = Get(argv[1]);
    Bytes A = Played(pc, 1), B = Played(pc, 2), C = Played(pc, 3), empty(260000, 0), fresh;
    std::memcpy(empty.data(), "FJ00", 4); fresh = empty; empty[5] = 3;
    Bytes broken = B, shortfile(B.begin(), B.begin() + 100000), nomark = B;
    for (size_t s = 0x80; s + 0x3b5c <= broken.size(); s += 0x3b5c) if (broken[s] == 3) broken[s + 0x200] ^= 0x55;
    nomark[0] = 'X';
    Check("grades: save 3, new 1, empty 1, broken / short / no mark 0", sv::Grade(pc) == 3 && sv::Grade(A) == 3 && sv::Grade(fresh) == 1 && sv::Grade(empty) == 1 && sv::Grade(broken) == 0 && sv::Grade(shortfile) == 0 && sv::Grade(nomark) == 0);

    Fresh(); Run(true, Save(fresh)); Run(true, Save(A)); Check("a save goes to both places", Both(A));
    Run(true, Save(B)); Check("the one before is kept in both", Get(own / "save.bin.previous") == A && Get(dir / "save.bin.previous") == A && Both(B));
    Uninstall(); Run(true); Check("uninstalled, installed: there again", Both(B) && Backups() == 0);
    Uninstall(); Run(false, Save(fresh)); Check("without access the folder stays", Get(dir / "save.bin") == B);
    Run(true); Check("... and beats the empty new save when access comes", Both(B));
    Run(false, Save(C)); Check("without access: only the app's copy", Get(own / "save.bin") == C && Get(dir / "save.bin") == B);
    Run(true); Check("access again: the played one to the folder, the other kept", Both(C) && Kept(B));

    Fresh(); Run(true, Save(fresh)); Run(true, Save(A)); Set(dir / "save.bin", pc);
    { struct timespec t[2] = {{1000000000, 0}, {1000000000, 0}}; utimensat(AT_FDCWD, (dir / "save.bin").c_str(), t, 0); }
    Run(true); Check("a file from the PC (an old date) is taken, the app's kept", Both(pc) && Kept(A));
    for (const auto &[what, f] : {std::pair<const char *, Bytes>{"broken sums", broken}, {"too short", shortfile}, {"no mark", nomark}}) {
        const size_t n = Backups(); Set(dir / "save.bin", f); Run(true);
        Check((std::string("a bad file changes nothing: ") + what).c_str(), Both(pc) && Backups() == n + 1);
    }
    Set(dir / "save.bin", empty); Run(true); Check("an empty file in the folder never wins", Both(pc));
    fs::remove(dir / "save.bin"); Run(true); Check("a deleted file in the folder comes back", Both(pc));

    Fresh(); Run(true, Save(A)); Run(true, [&] { Set(dir / "save.bin", pc); sv::Write(B); sv::Write(C); });
    Check("copied in while the game runs: it stays, the session's save beside it", Get(dir / "save.bin") == pc && Get(own / "save.bin") == C && Kept(C));
    Run(true); Check("... and is taken at the next start", Both(pc) && Kept(C));

    Fresh(); Set(own / "save.bin", A); Run(true); Check("the update from the first delivered APK: its save to the folder", Both(A));
    Fresh(); Set(dir / "save.bin", B); Set(own / "save.bin", A); SyncTime(1000); Run(true); Check("a restored older backup loses to the folder", Both(B) && Kept(A));
    Fresh(); Set(dir / "save.bin", B); Set(own / "save.bin", A); SyncTime(4000000000); Run(true); Check("no history: the newer one, the other kept", Both(A) && Kept(B));
    Fresh(); Run(true, Save(A)); Run(false, Save(B)); Set(dir / "save.bin", C); SyncTime(1000); Run(true); Check("both changed: the later one", Both(C) && Kept(B));
    Fresh(); Run(true, Save(A)); Run(true, Save(empty)); Run(true); Check("every file deleted in the game: stays deleted", Both(empty));
    Fresh(); Run(true, Save(A)); Run(true, Save(B)); Set(own / "save.bin", broken); Set(dir / "save.bin", shortfile); Run(true); Check("both broken: the one before", Both(A));

    Fresh(); Run(true, Save(A)); Run(false, Save(B)); chmod(dir.c_str(), 0555); Run(true, Save(C));
    Check("the folder cannot be written: the game goes on, nothing lost", Get(own / "save.bin") == C && Get(dir / "save.bin") == A);
    chmod(dir.c_str(), 0755); Run(true); Check("... and it follows when it can", Both(C) && Kept(A));

    // Killed at every step of a save: both files always whole, one of the two saves goes on; the folder alone (uninstalled right then) too.
    int n = 0; bool whole = true, alone = true;
    for (; n < 500; ++n) {
        Fresh(); Run(true, Save(A));
        const int st = Run(true, Save(B), n);
        const Bytes d = Get(dir / "save.bin"), o = Get(own / "save.bin");
        whole = whole && (d == A || d == B) && (o == A || o == B);
        Run(true); const Bytes r = Get(own / "save.bin"); whole = whole && Both(r) && r == o;
        Uninstall(); Set(dir / "save.bin", d); Run(true); alone = alone && Both(d);
        if (st == 0) break;
    }
    Check(("killed at each of " + std::to_string(n) + " steps of a save").c_str(), whole && alone && n > 8 && n < 500);
    bool safe = true; int m = 0;
    for (; m < 500; ++m) {  // the same while a start puts the PC's file in place
        Fresh(); Run(true, Save(A)); Set(dir / "save.bin", pc);
        const int st = Run(true, [] {}, m); Run(true);
        safe = safe && Both(pc) && Kept(A);
        if (st == 0) break;
    }
    Check(("killed at each of " + std::to_string(m) + " steps of taking a file").c_str(), safe && m > 8 && m < 500);
    if (std::getenv("FFD_SAVES_CANARY")) { Fresh(); Run(true, Save(A)); Run(true, Save(B)); Check("CANARY: the older save", Both(A)); }
    Fresh();
    std::printf("saves: %d checks, %s\n", count, bad ? "FAILED" : "all passed");
    return bad != 0;
}
