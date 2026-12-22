#include "core.h"
#include <bcrypt.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace bld {
namespace {
constexpr const char *kPackage = "com.square_enix.android_googleplay.ffl_gp";
uint32_t U16(const uint8_t *p) { return p[0] | p[1] << 8; }
uint32_t U32(const uint8_t *p) { return U16(p) | U16(p + 2) << 16; }
bool Exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
bool IsDir(const std::wstring &p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
std::vector<std::wstring> List(const std::wstring &dir) {
    std::vector<std::wstring> r;
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return r;
    do {
        const std::wstring n = f.cFileName;
        if (n != L"." && n != L"..") r.push_back(n);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    return r;
}
bool IsLink(const std::wstring &p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}
// Only ever called on folders this program made itself (.partial) or on an earlier build's own files.
void RemoveTree(const std::wstring &p) {
    if (IsDir(p)) {
        if (!IsLink(p))
            for (const auto &n : List(p)) RemoveTree(p + L"\\" + n);
        RemoveDirectoryW(p.c_str());
    } else {
        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(p.c_str());
    }
}
void MakeDirs(const std::wstring &p) {
    if (p.empty() || IsDir(p)) return;
    const size_t s = p.find_last_of(L'\\');
    if (s != std::wstring::npos && s > 2) MakeDirs(p.substr(0, s));
    CreateDirectoryW(p.c_str(), nullptr);
}
std::wstring LastError() {
    wchar_t b[400] = L"";
    const DWORD e = GetLastError();
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, b, 399, nullptr);
    std::wstring s = b;
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' ')) s.pop_back();
    return s;
}
bool WriteAll(const std::wstring &path, const Bytes &b, const std::function<void(uint64_t)> &step, std::wstring *why) {
    MakeDirs(path.substr(0, path.find_last_of(L'\\')));
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return *why = L"Could not write " + path + L"\n" + LastError(), false;
    for (uint64_t at = 0; at < b.n;) {
        const DWORD want = static_cast<DWORD>(std::min<uint64_t>(b.n - at, 4u << 20));
        DWORD done = 0;
        if (!WriteFile(h, b.p + at, want, &done, nullptr) || done != want) {
            *why = L"Could not write " + path + L"\n" + LastError();
            CloseHandle(h);
            return false;
        }
        at += done;
        step(done);
    }
    CloseHandle(h);
    return true;
}
std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}
bool Ends(const std::string &s, const char *e) {
    const size_t n = std::strlen(e);
    return s.size() >= n && !s.compare(s.size() - n, n, e);
}
// The texts of a binary AndroidManifest.xml (its string pool holds UTF-16 or UTF-8): the package and a version like "1.2.0".
void ReadManifest(const Bytes &b, bool *ours, std::string *version) {
    std::string flat;  // every printable character, both encodings, runs parted by \n
    for (int start = 0; start < 2; ++start) {
        std::string run;
        for (uint64_t i = static_cast<uint64_t>(start); i + 1 < b.n; i += 2) {
            const uint8_t c = b.p[i];
            if (b.p[i + 1] == 0 && c >= 32 && c < 127) run += static_cast<char>(c);
            else flat += run + "\n", run.clear();
        }
        flat += run + "\n";
    }
    for (uint64_t i = 0; i < b.n; ++i) flat += b.p[i] >= 32 && b.p[i] < 127 ? static_cast<char>(b.p[i]) : '\n';
    *ours = flat.find(kPackage) != std::string::npos;
    for (size_t at = 0; at < flat.size();) {
        const size_t e = flat.find('\n', at);
        const std::string t = flat.substr(at, e - at);
        at = e == std::string::npos ? flat.size() : e + 1;
        int dots = 0;
        bool ok = t.size() >= 3 && t.size() <= 12 && isdigit(static_cast<unsigned char>(t[0])) && isdigit(static_cast<unsigned char>(t.back()));
        for (char c : t) ok = ok && (isdigit(static_cast<unsigned char>(c)) || c == '.'), dots += c == '.';
        if (ok && dots >= 1 && version->empty()) *version = t;
    }
}
const Need *Find(const Pack &p, const char *kind) {
    for (const auto &n : p.files)
        if (n.kind == kind) return &n;
    return nullptr;
}
bool Good(const Bytes &b, const Need &n) { return b.n == n.size && Sha256(b.p, b.n) == n.sha; }

struct Scanner {
    const Pack &pack;
    Sources *s;
    int files = 0;
    void Worse(State *st, State now) { *st = std::max(*st, now); }
    void Obb(const Bytes &b) {
        if (s->obb_state == State::Ok) return;
        const Need *n = Find(pack, "obb");
        if (!n) return;
        if (Good(b, *n)) s->obb = b, s->obb_state = State::Ok;
        else Worse(&s->obb_state, b.n == n->size ? State::Bad : State::Other);
    }
    void Archive(const Bytes &b, int depth) {
        Zip z;
        if (!z.Open(b)) {
            // A cut-off download still begins as an archive but has no list of contents at its end.
            Worse(b.n < (20u << 20) ? &s->res_state : &s->obb_state, State::Bad);
            return;
        }
        if (const Entry *m = z.Find("AndroidManifest.xml")) {
            Bytes x;
            bool ours = false;
            std::string v;
            if (z.Read(*m, &x)) ReadManifest(x, &ours, &v);
            if (!ours) {
                s->other_app = true;
                return;
            }
            if (z.Find("classes.dex")) s->version = v;
        }
        std::map<std::string, Bytes> res;
        bool any = false, bad = !s->version.empty() && s->version != "1.2.0";
        for (const Entry &e : z.entries) {
            const std::string l = Lower(e.name);
            if (Ends(l, ".apk") && depth < 2) {
                Bytes in;
                if (z.Read(e, &in)) Archive(in, depth + 1);
                else Worse(&s->obb_state, State::Bad);
            } else if (Ends(l, ".obb")) {
                Bytes in;
                if (z.Read(e, &in)) Obb(in);
                else Worse(&s->obb_state, State::Bad);
            } else {
                for (const Need &n : pack.files)
                    if (n.kind == "res" && n.path == "assets/" + e.name) {
                        any = true;
                        Bytes in;
                        // (language.dat, one byte: the language the store gave this copy; any is right)
                        if (z.Read(e, &in) && (Good(in, n) || (e.name == "res/raw/language.dat" && in.n == 1))) res[n.path] = in;
                        else bad = true;
                    }
            }
        }
        if (any && s->res_state != State::Ok) {
            size_t want = 0;
            for (const Need &n : pack.files) want += n.kind == "res";
            if (!bad && res.size() == want) s->res = res, s->res_state = State::Ok;
            else Worse(&s->res_state, State::Other);
        }
    }
    void Path(const std::wstring &p, int depth, bool given) {
        if (IsDir(p)) {
            if (depth > 4 || (IsLink(p) && !given)) return;
            for (const auto &n : List(p)) Path(p + L"\\" + n, depth + 1, false);
            return;
        }
        const std::string l = Lower(U8(p));
        bool take = given;
        for (const char *e : {".apk", ".apks", ".xapk", ".apkm", ".zip", ".obb"}) take = take || Ends(l, e);
        if (!take || files > 200) return;
        ++files;
        Bytes b;
        if (!MapFile(p, &b) || b.n < 4) return;
        s->seen.push_back(p);
        if (!std::memcmp(b.p, "PK", 2)) Archive(b, 0);
        else if (!std::memcmp(b.p, "FFDL", 4)) Obb(b);
    }
};
}  // namespace

std::wstring W(const std::string &s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string U8(const std::wstring &s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(static_cast<size_t>(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
std::string Sha256(const uint8_t *p, uint64_t n) {
    BCRYPT_ALG_HANDLE a = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    uint8_t d[32] = {};
    bool ok = !BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0) && !BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0);
    for (uint64_t at = 0; ok && at < n;) {
        const ULONG k = static_cast<ULONG>(std::min<uint64_t>(n - at, 16u << 20));
        ok = !BCryptHashData(h, const_cast<uint8_t *>(p + at), k, 0);
        at += k;
    }
    ok = ok && !BCryptFinishHash(h, d, 32, 0);
    if (h) BCryptDestroyHash(h);
    if (a) BCryptCloseAlgorithmProvider(a, 0);
    std::string r;
    char b[3];
    for (uint8_t c : d) std::snprintf(b, 3, "%02x", c), r += b;
    return ok ? r : std::string();
}
bool MapFile(const std::wstring &path, Bytes *out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{};
    GetFileSizeEx(f, &n);
    HANDLE m = n.QuadPart ? CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    void *v = m ? MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0) : nullptr;
    if (m) CloseHandle(m);
    CloseHandle(f);
    if (!v) return false;
    out->p = static_cast<const uint8_t *>(v), out->n = static_cast<uint64_t>(n.QuadPart);
    out->hold = std::shared_ptr<void>(v, [](void *q) { UnmapViewOfFile(q); });
    return true;
}
std::wstring ExeDir() {
    wchar_t b[4096];
    const DWORD n = GetModuleFileNameW(nullptr, b, 4096);
    const std::wstring s(b, n);
    return s.substr(0, s.find_last_of(L'\\'));
}

bool Zip::Open(const Bytes &b) {
    data = b;
    entries.clear();
    if (b.n < 22) return false;
    uint64_t end = b.n;
    for (uint64_t i = b.n - 22;; --i) {
        if (U32(b.p + i) == 0x06054b50) {
            end = i;
            break;
        }
        if (!i || b.n - i > 22 + 65535) return false;
    }
    const uint32_t count = U16(b.p + end + 10), size = U32(b.p + end + 12), at = U32(b.p + end + 16);
    if (static_cast<uint64_t>(at) + size > end) return false;
    uint64_t q = at;
    for (uint32_t k = 0; k < count; ++k) {
        if (q + 46 > end || U32(b.p + q) != 0x02014b50) return false;
        Entry e;
        e.method = U16(b.p + q + 10), e.crc = U32(b.p + q + 16), e.csize = U32(b.p + q + 20), e.usize = U32(b.p + q + 24);
        const uint32_t nl = U16(b.p + q + 28), xl = U16(b.p + q + 30), cl = U16(b.p + q + 32);
        e.off = U32(b.p + q + 42);
        if (q + 46 + nl + xl + cl > end) return false;
        e.name.assign(reinterpret_cast<const char *>(b.p + q + 46), nl);
        if (!e.name.empty() && e.name.back() != '/') entries.push_back(e);
        q += 46 + nl + xl + cl;
    }
    return true;
}
const Entry *Zip::Find(const std::string &name) const {
    for (const Entry &e : entries)
        if (e.name == name) return &e;
    return nullptr;
}
bool Zip::Read(const Entry &e, Bytes *out) const {
    if (e.off + 30 > data.n || U32(data.p + e.off) != 0x04034b50) return false;
    const uint64_t at = e.off + 30 + U16(data.p + e.off + 26) + U16(data.p + e.off + 28);
    if (at + e.csize > data.n) return false;
    if (e.method == 0) {
        if (e.csize != e.usize) return false;
        *out = {data.p + at, e.usize, data.hold};
        return true;
    }
    if (e.method != 8 || e.csize > 0x7fffffff || e.usize > 0x7fffffff) return false;
    std::shared_ptr<void> buf(std::malloc(e.usize ? e.usize : 1), std::free);
    if (!buf) return false;
    const int n = stbi_zlib_decode_noheader_buffer(static_cast<char *>(buf.get()), static_cast<int>(e.usize),
                                                   reinterpret_cast<const char *>(data.p + at), static_cast<int>(e.csize));
    if (n < 0 || static_cast<uint64_t>(n) != e.usize) return false;
    *out = {static_cast<const uint8_t *>(buf.get()), e.usize, buf};
    return true;
}
bool Pack::Open(const std::wstring &path, std::wstring *why) {
    Bytes b, list;
    if (!MapFile(path, &b)) return *why = L"The file \"game-files.pack\" is missing. It must lie in the same folder as this program: unpack the whole download first.", false;
    const Entry *e = nullptr;
    if (!zip.Open(b) || !(e = zip.Find("files.txt")) || !zip.Read(*e, &list))
        return *why = L"The file \"game-files.pack\" is damaged. Please download the builder again.", false;
    const std::string t(reinterpret_cast<const char *>(list.p), list.n);
    for (size_t at = 0; at < t.size();) {
        size_t eol = t.find('\n', at);
        if (eol == std::string::npos) eol = t.size();
        char sha[65] = "", kind[16] = "";
        unsigned long long size = 0;
        int used = 0;
        const std::string l = t.substr(at, eol - at);
        if (std::sscanf(l.c_str(), "%64s %llu %15s %n", sha, &size, kind, &used) == 3) files.push_back({sha, kind, l.substr(static_cast<size_t>(used)), size});
        at = eol + 1;
    }
    for (const Need &n : files)  // (paths from our own pack; never outside the game folder all the same)
        if (n.path.empty() || n.path.find("..") != std::string::npos || n.path.find(':') != std::string::npos || n.path[0] == '/')
            return *why = L"The file \"game-files.pack\" is damaged. Please download the builder again.", false;
    return !files.empty();
}

void Scan(const std::vector<std::wstring> &paths, const Pack &pack, Sources *s) {
    Scanner c{pack, s};
    for (const auto &p : paths) c.Path(p, 0, true);
}
std::wstring Explain(const Sources &s) {
    if (s.obb_state == State::Ok && s.res_state == State::Ok) return L"";
    if (s.seen.empty()) return L"";
    std::wstring r;
    if (!s.version.empty() && s.version != "1.2.0")
        return L"This is version " + W(s.version) + L" of the game. The builder needs version 1.2.0.";
    if (s.obb_state == State::Missing && s.res_state == State::Missing)
        return s.other_app ? L"These files belong to a different app, not to Final Fantasy Dimensions." : L"No Final Fantasy Dimensions files found there.";
    if (s.obb_state == State::Missing) r = L"Still needed: split_asset_pack.apk (about 200 MB, the game's data).";
    else if (s.obb_state == State::Bad) r = L"The game data file is damaged or was not copied completely. Copy it from your device again.";
    else if (s.obb_state == State::Other) r = L"The game data is not from version 1.2.0. The builder needs version 1.2.0.";
    if (s.res_state == State::Missing) r += (r.empty() ? L"" : L"\n") + std::wstring(L"Still needed: base.apk (about 4 MB).");
    else if (s.res_state != State::Ok) r += (r.empty() ? L"" : L"\n") + std::wstring(L"The base.apk is damaged, changed or not version 1.2.0.");
    return r;
}
bool IsGameFolder(const std::wstring &d) { return Exists(d + L"\\ffd.exe") && IsDir(d + L"\\assets"); }
std::wstring TargetFor(const std::wstring &chosen) {
    std::wstring c = chosen;
    while (c.size() > 3 && c.back() == L'\\') c.pop_back();
    if (!Exists(c) || (IsDir(c) && List(c).empty() && c.size() > 3) || IsGameFolder(c)) return c;
    return c + (c.back() == L'\\' ? L"" : L"\\") + L"FFD-pixel-remaster";
}

bool Build(const Pack &pack, const Sources &s, const std::wstring &out, const Progress &pr, std::wstring *why) {
    const std::wstring part = out + L".partial", old = out + L".old";
    const std::wstring parent = out.substr(0, out.find_last_of(L'\\') + 1);
    if (s.obb_state != State::Ok || s.res_state != State::Ok) return *why = Explain(s), false;
    if (Exists(out) && !IsGameFolder(out) && !(IsDir(out) && List(out).empty()))
        return *why = L"The folder already holds other files:\n" + out + L"\nPlease choose another place.", false;
    if (Exists(old)) return *why = L"A folder of an interrupted update is in the way:\n" + old + L"\nIt may hold your saves. Please move it away and try again.", false;
    MakeDirs(parent.substr(0, parent.size() - 1));
    uint64_t total = 1, done = 0;
    for (const Need &n : pack.files) total += 2 * n.size;
    ULARGE_INTEGER room{};
    if (GetDiskFreeSpaceExW(parent.c_str(), &room, nullptr, nullptr) && room.QuadPart < total / 2 + (32u << 20))
        return *why = L"Not enough free space there: " + std::to_wstring((total / 2 >> 20) + 32) + L" MB are needed.", false;
    if (IsGameFolder(out)) {  // a running game holds its own files
        HANDLE h = CreateFileW((out + L"\\ffd.exe").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return *why = L"The game in that folder seems to be running. Please close it and try again.", false;
        CloseHandle(h);
    }
    RemoveTree(part);
    const auto step = [&](uint64_t n) { done += n; };
    const auto fail = [&] { return RemoveTree(part), false; };
    if (!CreateDirectoryW(part.c_str(), nullptr)) return *why = L"Could not make a folder there:\n" + part + L"\n" + LastError(), false;
    const auto to = [&](const std::string &p) {
        std::wstring w = part + L"\\" + W(p);
        std::replace(w.begin(), w.end(), L'/', L'\\');
        return w;
    };
    const auto say = [&](const wchar_t *t) { pr(static_cast<int>(done * 1000 / total), t); };
    const auto put = [&](const std::wstring &path, const Bytes &b, const wchar_t *t) {
        return WriteAll(path, b, [&](uint64_t n) { step(n), say(t); }, why);
    };
    for (const Need &n : pack.files) {
        if (n.kind == "pack") {
            const Entry *e = pack.zip.Find("game/" + n.path);
            Bytes b;
            if (!e || !pack.zip.Read(*e, &b) || !Good(b, n)) {
                *why = L"The file \"game-files.pack\" is damaged. Please download the builder again.";
                return fail();
            }
            if (!put(to(n.path), b, L"Copying the game and its pictures...")) return fail();
        } else if (n.kind == "obb") {
            if (!put(to(n.path), s.obb, L"Copying the game data from your files...")) return fail();
        } else if (n.kind == "res") {
            if (!put(to(n.path), s.res.at(n.path), L"Copying the game data from your files...")) return fail();
        }
    }
    for (const Need &n : pack.files) {  // the English title logo: decoded from the player's own data by the game itself
        if (n.kind != "logo") continue;
        say(L"Preparing the title picture...");
        const std::wstring tmp = part + L"\\logo.tmp";
        std::wstring cmd = L"\"" + part + L"\\ffd.exe\" --data assets --dump-texture efcimg3_39_0.dat logo.tmp";  // (from its own folder: any folder name works)
        STARTUPINFOW si{};
        si.cb = sizeof si, si.dwFlags = STARTF_USESHOWWINDOW, si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        DWORD code = 1;
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, part.c_str(), &si, &pi)) {
            if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
            else TerminateProcess(pi.hProcess, 1), WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
        }
        const std::wstring dst = to(n.path);
        MakeDirs(dst.substr(0, dst.find_last_of(L'\\')));
        if (code || !MoveFileW((tmp + L"\\efcimg3_39_0.dat.png").c_str(), dst.c_str())) {
            *why = L"The finished game could not be started to prepare the title picture. A virus scanner may have blocked ffd.exe.";
            return fail();
        }
        RemoveTree(tmp), step(n.size);
        DeleteFileW((part + L"\\ffd.log").c_str());
        RemoveTree(part + L"\\save");
    }
    for (const Need &n : pack.files) {  // everything once more, from the disk
        Bytes b;
        const bool lang = n.path == "assets/res/raw/language.dat";
        if (!MapFile(to(n.path), &b) || !(Good(b, n) || (lang && b.n == 1))) {
            *why = L"A file did not arrive correctly: " + W(n.path) + L"\nPlease try again, or choose another drive.";
            b = {};
            return fail();
        }
        step(n.size), say(L"Checking every file...");
    }
    const bool update = IsGameFolder(out);
    if (update) {
        if (!MoveFileW(out.c_str(), old.c_str())) {
            *why = L"The game in that folder seems to be in use. Please close it (and any window showing that folder) and try again.";
            return fail();
        }
    } else if (Exists(out)) {
        RemoveDirectoryW(out.c_str());  // (empty)
    }
    if (!MoveFileW(part.c_str(), out.c_str())) {
        *why = L"Could not put the finished folder in place:\n" + out + L"\n" + LastError();
        if (update) MoveFileW(old.c_str(), out.c_str());
        return fail();
    }
    if (update) {  // the player's own things go over: saves, own pictures, anything this program did not put there
        bool all = true;
        const auto over = [&](const std::wstring &rel) {
            for (const auto &n : List(old + rel))
                if (!Exists(out + rel + L"\\" + n)) all = MoveFileW((old + rel + L"\\" + n).c_str(), (out + rel + L"\\" + n).c_str()) && all;
        };
        over(L"");
        MakeDirs(out + L"\\assets\\override");
        over(L"\\assets\\override");
        if (!all) {
            *why = L"The game is built, but some of your own files (saves?) could not be moved over. They are still here:\n" + old;
            return false;
        }
        RemoveTree(old);
    }
    pr(1000, L"Done.");
    return true;
}
}  // namespace bld
