// apk.cpp -- see apk.h. Formats: ZIP (APPNOTE), APK Signature Scheme v2 and v3 (source.android.com), PKCS#8 / X.509 in DER.
#include "apk.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace bld {
namespace {
using Str = std::string;  // (raw bytes)
constexpr const char *kOurs = "com.ffd.pixelremaster";
constexpr const wchar_t *kPackBad = L"The file \"android-files.pack\" is damaged. Please download the builder again.";
constexpr const wchar_t *kKeyName = L"\\android-signing-key.pem";

bool Exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::wstring Windows() {
    wchar_t b[400] = L"";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, GetLastError(), 0, b, 399, nullptr);
    std::wstring s = b;
    while (!s.empty() && s.back() <= L' ') s.pop_back();
    return s;
}
Str Le(uint64_t v, int n) {
    Str r;
    for (int i = 0; i < n; ++i) r += static_cast<char>(v >> (8 * i));
    return r;
}
uint64_t Get(const uint8_t *p, int n) {
    uint64_t v = 0;
    for (int i = n; i--;) v = v << 8 | p[i];
    return v;
}
Str Lp(const Str &s) { return Le(s.size(), 4) + s; }  // length-prefixed, as the signature schemes have everything
const uint8_t *P(const Str &s) { return reinterpret_cast<const uint8_t *>(s.data()); }
Str Hash(const uint8_t *p, uint64_t n) {
    const Str hex = Sha256(p, n);
    Str r;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) r += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    return r;
}

// ---- DER ----
Str Der(int tag, const Str &c) {
    Str r(1, static_cast<char>(tag));
    if (c.size() < 128) return r + static_cast<char>(c.size()) + c;
    Str n;
    for (size_t v = c.size(); v; v >>= 8) n.insert(n.begin(), static_cast<char>(v));
    return r + static_cast<char>(0x80 | n.size()) + n + c;
}
Str Int(Str b) {  // a positive number, big-endian
    while (b.size() > 1 && !b[0]) b.erase(0, 1);
    if (b.empty() || (b[0] & 0x80)) b.insert(b.begin(), '\0');
    return Der(2, b);
}
struct Reader {  // the next element of `s`; false at its end or when it is not that tag
    Str s;
    size_t at = 0;
    bool Next(int tag, Str *c) {
        if (at + 2 > s.size() || static_cast<uint8_t>(s[at]) != tag) return false;
        size_t q = at + 1, n = static_cast<uint8_t>(s[q++]);
        if (n & 0x80) {
            size_t k = n & 0x7f;
            if (!k || k > 4 || q + k > s.size()) return false;
            for (n = 0; k--;) n = n << 8 | static_cast<uint8_t>(s[q++]);
        }
        if (n > s.size() - q) return false;
        *c = s.substr(q, n), at = q + n;
        return true;
    }
};
const Str kNull("\x05\x00", 2);
Str Rsa() { return Der(0x30, Der(6, "\x2a\x86\x48\x86\xf7\x0d\x01\x01\x01") + kNull); }
Str RsaSha256() { return Der(0x30, Der(6, "\x2a\x86\x48\x86\xf7\x0d\x01\x01\x0b") + kNull); }
Str Spki(const Str &n, const Str &e) { return Der(0x30, Rsa() + Der(3, Str(1, '\0') + Der(0x30, Int(n) + Int(e)))); }

// ---- the key ----
struct Key {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE h = nullptr;
    Str spki, cert;
    ULONG bits = 0;
    Key() { BCryptOpenAlgorithmProvider(&alg, BCRYPT_RSA_ALGORITHM, nullptr, 0); }
    ~Key() {
        if (h) BCryptDestroyKey(h);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    Key(const Key &) = delete;
    Key &operator=(const Key &) = delete;
    Str Sign(const Str &data) const {
        Str d = Hash(P(data), data.size()), out(1024, '\0');
        BCRYPT_PKCS1_PADDING_INFO pad{BCRYPT_SHA256_ALGORITHM};
        ULONG n = 0;
        if (d.size() != 32 || BCryptSignHash(h, &pad, reinterpret_cast<PUCHAR>(d.data()), 32, reinterpret_cast<PUCHAR>(out.data()), 1024, &n, BCRYPT_PAD_PKCS1)) return "";
        out.resize(n);
        return out;
    }
    bool Verify(const Str &data, Str sig) const {
        Str d = Hash(P(data), data.size());
        BCRYPT_PKCS1_PADDING_INFO pad{BCRYPT_SHA256_ALGORITHM};
        return d.size() == 32 && !BCryptVerifySignature(h, &pad, reinterpret_cast<PUCHAR>(d.data()), 32, reinterpret_cast<PUCHAR>(sig.data()), static_cast<ULONG>(sig.size()), BCRYPT_PAD_PKCS1);
    }
};
Str Pem(const char *what, const Str &der) {
    DWORD n = 0;
    CryptBinaryToStringA(P(der), static_cast<DWORD>(der.size()), CRYPT_STRING_BASE64, nullptr, &n);
    Str t(n, '\0');
    CryptBinaryToStringA(P(der), static_cast<DWORD>(der.size()), CRYPT_STRING_BASE64, t.data(), &n);
    t.resize(n);
    return Str("-----BEGIN ") + what + "-----\r\n" + t + "-----END " + what + "-----\r\n";
}
Str UnPem(const Str &text, const char *what) {
    const Str a = Str("-----BEGIN ") + what + "-----", b = Str("-----END ") + what + "-----";
    const size_t i = text.find(a), j = text.find(b);
    if (i == Str::npos || j == Str::npos || j < i) return "";
    const Str t = text.substr(i + a.size(), j - i - a.size());
    DWORD n = 0;
    if (!CryptStringToBinaryA(t.data(), static_cast<DWORD>(t.size()), CRYPT_STRING_BASE64, nullptr, &n, nullptr, nullptr)) return "";
    Str r(n, '\0');
    if (!CryptStringToBinaryA(t.data(), static_cast<DWORD>(t.size()), CRYPT_STRING_BASE64, reinterpret_cast<BYTE *>(r.data()), &n, nullptr, nullptr)) return "";
    r.resize(n);
    return r;
}
Str MakeKeyText() {
    Key k;
    ULONG n = 0;
    if (!k.alg || BCryptGenerateKeyPair(k.alg, &k.h, 3072, 0) || BCryptFinalizeKeyPair(k.h, 0)) return "";
    if (BCryptExportKey(k.h, nullptr, BCRYPT_RSAFULLPRIVATE_BLOB, nullptr, 0, &n, 0)) return "";
    Str b(n, '\0');
    if (BCryptExportKey(k.h, nullptr, BCRYPT_RSAFULLPRIVATE_BLOB, reinterpret_cast<PUCHAR>(b.data()), n, &n, 0)) return "";
    BCRYPT_RSAKEY_BLOB hd;
    std::memcpy(&hd, b.data(), sizeof hd);
    size_t at = sizeof hd;
    const auto take = [&](ULONG c) { at += c; return b.substr(at - c, c); };
    const Str e = take(hd.cbPublicExp), m = take(hd.cbModulus), p = take(hd.cbPrime1), q = take(hd.cbPrime2);
    const Str dp = take(hd.cbPrime1), dq = take(hd.cbPrime2), qi = take(hd.cbPrime1), d = take(hd.cbModulus);
    const Str rsa = Der(0x30, Int(Str(1, '\0')) + Int(m) + Int(e) + Int(d) + Int(p) + Int(q) + Int(dp) + Int(dq) + Int(qi));
    const Str pkcs8 = Der(0x30, Int(Str(1, '\0')) + Rsa() + Der(4, rsa));
    // The certificate: signed by itself, nothing about the player or this PC in it.
    Str serial(8, '\0');
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(serial.data()), 8, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return "";
    serial[0] = static_cast<char>((serial[0] & 0x7f) | 0x40);
    const Str name = Der(0x30, Der(0x31, Der(0x30, Der(6, "\x55\x04\x03") + Der(12, "FFD Pixel Remaster"))));
    const Str when = Der(0x30, Der(0x17, "200101000000Z") + Der(0x18, "20991231235959Z"));
    const Str tbs = Der(0x30, Der(0xa0, Int("\x02")) + Int(serial) + RsaSha256() + name + when + name + Spki(m, e));
    const Str sig = k.Sign(tbs);
    if (sig.empty()) return "";
    const Str cert = Der(0x30, tbs + RsaSha256() + Der(3, Str(1, '\0') + sig));
    return "The signing key of your own FFD Pixel Remaster APKs. Keep it: only APKs signed with it can update the installed game.\r\n"
           "Do not give it to anybody.\r\n" + Pem("PRIVATE KEY", pkcs8) + Pem("CERTIFICATE", cert);
}
bool ParseKey(const Str &text, Key *k) {
    const Str der = UnPem(text, "PRIVATE KEY");
    k->cert = UnPem(text, "CERTIFICATE");
    Str all, v, alg, oct, rsa, f[6];
    Reader a{der}, c;
    if (!a.Next(0x30, &all)) return false;
    c = Reader{all};
    if (!c.Next(2, &v) || !c.Next(0x30, &alg) || Der(0x30, alg) != Rsa() || !c.Next(4, &oct)) return false;
    Reader o{oct};
    if (!o.Next(0x30, &rsa)) return false;
    Reader r{rsa};
    for (Str &x : f) {  // version, n, e, d, p, q
        if (!r.Next(2, &x)) return false;
        while (x.size() > 1 && !x[0]) x.erase(0, 1);
    }
    const Str &n = f[1], &e = f[2], &p = f[4], &q = f[5];
    BCRYPT_RSAKEY_BLOB hd{BCRYPT_RSAPRIVATE_MAGIC, static_cast<ULONG>(n.size() * 8), static_cast<ULONG>(e.size()), static_cast<ULONG>(n.size()), static_cast<ULONG>(p.size()), static_cast<ULONG>(q.size())};
    k->bits = hd.BitLength;
    // (up to 3072 bits: the schemes pair a longer key with SHA-512, which this program does not write)
    if (k->bits < 2048 || k->bits > 3072) return false;
    Str b(reinterpret_cast<const char *>(&hd), sizeof hd);
    b += e + n + p + q;
    if (!k->alg || BCryptImportKeyPair(k->alg, nullptr, BCRYPT_RSAPRIVATE_BLOB, &k->h, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(b.size()), 0)) return false;
    k->spki = Spki(n, e);
    return k->cert.find(k->spki) != Str::npos && k->Verify("ffd", k->Sign("ffd"));  // (key and certificate belong together, and the key works)
}
bool ReadText(const std::wstring &p, Str *t) {
    Bytes b;
    if (!MapFile(p, &b) || b.n > 65536) return false;
    t->assign(reinterpret_cast<const char *>(b.p), b.n);
    return true;
}
// A new file with these bytes, really on the disk; never over a file that is there.
bool WriteNew(const std::wstring &p, const Str &t) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(h, t.data(), static_cast<DWORD>(t.size()), &n, nullptr) && n == t.size() && FlushFileBuffers(h);
    CloseHandle(h);
    Str back;
    if (ok && ReadText(p, &back) && back == t) return true;
    DeleteFileW(p.c_str());
    return false;
}
// The key file's text comes whole or not at all: written beside it, then renamed (which never replaces a file).
bool PutKey(const std::wstring &dir, const Str &text, std::wstring *why) {
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    const std::wstring f = KeyFile(dir), t = f + L"." + std::to_wstring(GetCurrentProcessId()) + L".new";
    if (WriteNew(t, text)) {
        if (MoveFileExW(t.c_str(), f.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        *why = Windows();
        DeleteFileW(t.c_str());
    } else {
        *why = Windows();
    }
    *why = L"The signing key could not be saved:\n" + f + L"\n" + *why;
    return false;
}
bool LoadKey(const std::wstring &dir, Key *k, bool *made, std::wstring *why) {
    const std::wstring f = KeyFile(dir);
    if (dir.empty()) return *why = L"Windows does not say where your profile folder is: no place for the signing key.", false;
    if (!Exists(f)) {
        const Str t = MakeKeyText();
        if (t.empty()) return *why = L"Windows could not make a signing key.", false;
        if (PutKey(dir, t, why)) *made = true;
        else if (!Exists(f)) return false;  // (there now: another builder window was faster, its key counts)
    }
    Str t;
    if (ReadText(f, &t) && ParseKey(t, k)) return true;
    *why = L"Your signing key cannot be read (it was not changed):\n" + f + L"\nPlease drop your backup of the key into this window.";
    return false;
}

// ---- the APK ----
uint32_t Crc(const uint8_t *p, uint64_t n) {
    static const auto t = [] {
        std::vector<uint32_t> v(256);
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
            v[i] = c;
        }
        return v;
    }();
    uint32_t c = ~0u;
    while (n--) c = t[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
// The schemes' digest: the entries, the central directory and the end record (its offset: where the signing block begins) in pieces of 1 MB.
Str Digest(const uint8_t *body, uint64_t body_n, const Str &cd, const Str &eocd, const std::function<void(uint64_t)> &step) {
    Str all, piece;
    uint32_t count = 0;
    const auto add = [&](const uint8_t *p, uint64_t n) {
        for (uint64_t at = 0; at < n; at += 1u << 20, ++count) {
            const uint64_t k = std::min<uint64_t>(n - at, 1u << 20);
            piece = "\xa5" + Le(k, 4);
            piece.append(reinterpret_cast<const char *>(p + at), k);
            all += Hash(P(piece), piece.size());
            step(k);
        }
    };
    add(body, body_n), add(P(cd), cd.size()), add(P(eocd), eocd.size());
    const Str top = "\x5a" + Le(count, 4) + all;
    return Hash(P(top), top.size());
}
constexpr uint32_t kRsaSha256 = 0x0103;  // RSASSA-PKCS1-v1_5 with SHA2-256, 1 MB pieces
Str SigningBlock(const Key &k, const Str &digest) {
    const Str digests = Lp(Lp(Le(kRsaSha256, 4) + Lp(digest))), certs = Lp(Lp(k.cert));
    const auto sigs = [&](const Str &data) {
        const Str s = k.Sign(data);
        return s.empty() ? s : Lp(Lp(Le(kRsaSha256, 4) + Lp(s)));
    };
    // (v2's attribute: "also signed with v3", so that nobody can strip that one unseen)
    const Str d2 = digests + certs + Lp(Lp(Le(0xbeeff00d, 4) + Le(3, 4))), s2 = sigs(d2);
    const Str range = Le(28, 4) + Le(0x7fffffff, 4);  // (v3: Android 9 and newer)
    const Str d3 = digests + certs + range + Lp(""), s3 = sigs(d3);
    if (s2.empty() || s3.empty()) return "";
    const Str v2 = Lp(Lp(Lp(d2) + s2 + Lp(k.spki))), v3 = Lp(Lp(Lp(d3) + range + s3 + Lp(k.spki)));
    const auto pair = [](uint32_t id, const Str &v) { return Le(v.size() + 4, 8) + Le(id, 4) + v; };
    const Str pairs = pair(0x7109871a, v2) + pair(0xf05368c0, v3);
    const Str size = Le(pairs.size() + 8 + 16, 8);
    return size + pairs + size + "APK Sig Block 42";
}
bool Same(const Bytes &b, const Need &n) {  // (language.dat, one byte: the language the store gave the player's copy; any is right)
    return (n.path == "assets/res/raw/language.dat" && b.n == 1) || (b.n == n.size && Sha256(b.p, b.n) == n.sha);
}
bool IsOurApk(const std::wstring &p) {
    Bytes b, m;
    Zip z;
    const Entry *e = nullptr;
    if (!MapFile(p, &b) || !z.Open(b) || !(e = z.Find("AndroidManifest.xml")) || !z.Read(*e, &m)) return false;
    Str wide;
    for (const char *c = kOurs; *c; ++c) wide += *c, wide += '\0';
    const Str t(reinterpret_cast<const char *>(m.p), m.n);
    return t.find(kOurs) != Str::npos || t.find(wide) != Str::npos;
}
}  // namespace

bool OpenAndroidPack(const std::wstring &path, Pack *p, std::wstring *why) {
    if (!Exists(path)) return *why = L"The file \"android-files.pack\" is missing. It must lie in the same folder as this program: unpack the whole download first.", false;
    std::wstring w;
    if (!p->Open(path, &w)) return *why = kPackBad, false;
    return true;
}
std::wstring KeyDir() {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) r = std::wstring(p) + L"\\FFD Pixel Remaster Builder";
    CoTaskMemFree(p);
    return r;
}
std::wstring KeyFile(const std::wstring &dir) { return dir + kKeyName; }
bool HasKey(const std::wstring &dir) { return Exists(KeyFile(dir)); }
bool ImportKey(const std::wstring &from, const std::wstring &dir, bool replace, bool *differs, std::wstring *why) {
    Str t, old;
    *differs = false;
    {
        Key k;
        if (!ReadText(from, &t) || !ParseKey(t, &k)) return *why = L"This file is not a signing key of this builder, or it is damaged:\n" + from, false;
    }
    const std::wstring f = KeyFile(dir);
    if (Exists(f)) {
        if (ReadText(f, &old) && old == t) return true;
        if (!replace) return *differs = true, *why = L"This PC already has another signing key.", false;
        SYSTEMTIME s;
        GetLocalTime(&s);
        wchar_t d[80];
        std::swprintf(d, 80, L"\\android-signing-key.before-%04d%02d%02d-%02d%02d%02d.pem", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
        if (!MoveFileW(f.c_str(), (dir + d).c_str())) return *why = L"The present key could not be kept under another name:\n" + Windows(), false;
        if (PutKey(dir, t, why)) return true;
        MoveFileW((dir + d).c_str(), f.c_str());
        return false;
    }
    return PutKey(dir, t, why);
}
bool BackupKey(const std::wstring &dir, const std::wstring &to, std::wstring *why) {
    Str t, there;
    if (!ReadText(KeyFile(dir), &t)) return *why = L"The signing key could not be read:\n" + KeyFile(dir), false;
    if (Exists(to)) {
        if (ReadText(to, &there) && there == t) return true;
        return *why = L"There is another file with this name. It was not changed; please choose another name.", false;
    }
    if (!WriteNew(to, t)) return *why = L"The copy could not be written:\n" + to + L"\n" + Windows(), false;
    return true;
}
std::wstring ApkFor(const std::wstring &game) { return game + L".apk"; }

bool BuildApk(const Pack &app, const std::wstring &game, const std::wstring &apk, const std::wstring &key_dir, const Progress &pr, bool *new_key, std::wstring *why) {
    *new_key = false;
    if (Exists(apk) && !IsOurApk(apk)) return *why = L"There is another file with this name. It was not changed:\n" + apk, false;
    uint64_t size = 1, done = 0;
    for (const Need &n : app.files) size += n.size;
    ULARGE_INTEGER room{};
    if (GetDiskFreeSpaceExW(apk.substr(0, apk.find_last_of(L'\\') + 1).c_str(), &room, nullptr, nullptr) && room.QuadPart < size + (16u << 20))
        return *why = L"Not enough free space for the APK: " + std::to_wstring((size >> 20) + 16) + L" MB are needed.", false;
    const auto say = [&](uint64_t n, const wchar_t *t) { done += n, pr(static_cast<int>(std::min<uint64_t>(done * 1000 / (4 * size), 999)), t); };
    say(0, L"Preparing the signing key...");
    Key key;
    if (!LoadKey(key_dir, &key, new_key, why)) return false;

    const std::wstring part = apk + L".partial";
    FILE *f = _wfopen(part.c_str(), L"wb");
    if (!f) return *why = L"Could not write " + part + L"\nPlease choose a folder of your own for the game (not the top of drive C:).", false;
    const auto fail = [&](const std::wstring &t) {
        if (f) std::fclose(f);
        DeleteFileW(part.c_str());
        *why = t;
        return false;
    };
    const std::wstring kDisk = L"The APK could not be written (is the drive full?):\n" + part;
    std::setvbuf(f, nullptr, _IOFBF, 1 << 20);
    uint64_t at = 0;
    const auto put = [&](const void *p, uint64_t n) { return at += n, std::fwrite(p, 1, n, f) == n; };
    Str cd;
    for (const Need &n : app.files) {
        Bytes b;       // the content
        Entry e;       // how the APK holds it
        const uint8_t *raw = nullptr;
        if (n.kind == "app") {
            const Entry *s = app.zip.Find("apk/" + n.path);
            if (!s || !app.zip.Read(*s, &b) || !Same(b, n)) return fail(kPackBad);
            e = *s;
            raw = s->method ? app.zip.data.p + s->off + 30 + Get(app.zip.data.p + s->off + 26, 2) + Get(app.zip.data.p + s->off + 28, 2) : b.p;
        } else {
            std::wstring w = game + L"\\" + W(n.path);
            std::replace(w.begin(), w.end(), L'/', L'\\');
            if (!MapFile(w, &b) || !Same(b, n)) return fail(L"A file of the finished game is missing or not the right one: " + W(n.path));
            e.csize = e.usize = b.n, raw = b.p;
        }
        e.crc = Crc(b.p, b.n);
        // Stored files begin at multiples of 4 (native libraries: 16384, so that Android maps them straight from the APK).
        const Str &name = n.path;
        const bool so = name.size() > 3 && !name.compare(name.size() - 3, 3, ".so");
        const uint64_t align = e.method ? 1 : so ? 16384 : 4;
        Str extra;
        if (align > 1) {  // (Android's own alignment field: id, size, the alignment, zeros)
            const uint64_t pad = (align - (at + 30 + name.size() + 6) % align) % align;
            extra = Le(0xd935, 2) + Le(2 + pad, 2) + Le(align, 2) + Str(pad, '\0');
        }
        // version, flags (names in ASCII), method, one fixed time (2020-01-01), sums and sizes
        const Str common = Le(10 + (e.method ? 10 : 0), 2) + Le(0, 2) + Le(e.method, 2) + Le(0, 2) + Le(40 << 9 | 1 << 5 | 1, 2) + Le(e.crc, 4) + Le(e.csize, 4) + Le(e.usize, 4) + Le(name.size(), 2);
        cd += Le(0x02014b50, 4) + Le(20, 2) + common + Le(0, 2) + Le(0, 2) + Le(0, 2) + Le(0, 2) + Le(0, 4) + Le(at, 4) + name;
        const Str head = Le(0x04034b50, 4) + common + Le(extra.size(), 2) + name + extra;
        if (!put(head.data(), head.size())) return fail(kDisk);
        for (uint64_t q = 0; q < e.csize; q += 4u << 20) {
            const uint64_t k = std::min<uint64_t>(e.csize - q, 4u << 20);
            if (!put(raw + q, k)) return fail(kDisk);
            say(k, L"Android: writing the APK...");
        }
    }
    const uint64_t body = at;
    const auto end = [&](uint64_t off) { return Le(0x06054b50, 4) + Le(0, 4) + Le(app.files.size(), 2) + Le(app.files.size(), 2) + Le(cd.size(), 4) + Le(off, 4) + Le(0, 2); };
    if (std::fflush(f)) return fail(kDisk);
    Str digest;
    {
        Bytes b;
        // (read back while still open for writing, so not with MapFile, which wants the file for itself)
        HANDLE h = CreateFileW(part.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        HANDLE m = h == INVALID_HANDLE_VALUE ? nullptr : CreateFileMappingW(h, nullptr, PAGE_READONLY, 0, 0, nullptr);
        const uint8_t *v = m ? static_cast<const uint8_t *>(MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0)) : nullptr;
        if (v) digest = Digest(v, body, cd, end(body), [&](uint64_t n) { say(n, L"Android: signing the APK..."); }), UnmapViewOfFile(v);
        if (m) CloseHandle(m);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    const Str block = digest.empty() ? "" : SigningBlock(key, digest);
    if (block.empty()) return fail(L"The APK could not be signed.");
    const Str tail = block + cd + end(body + block.size());
    bool ok = put(tail.data(), tail.size()) && !std::fflush(f);
    ok = !std::fclose(f) && ok, f = nullptr;
    if (!ok) return fail(kDisk);
    {  // everything once more, from the disk: every file, and the signature over what is there
        const std::wstring kBad = L"The APK did not arrive correctly on the drive. Please try again, or choose another drive.";
        Bytes b;
        Zip z;
        if (!MapFile(part, &b) || b.n != at || !z.Open(b) || z.entries.size() != app.files.size()) return b = {}, z = {}, fail(kBad);
        for (size_t i = 0; i < z.entries.size(); ++i) {
            Bytes c;
            if (z.entries[i].name != app.files[i].path || !z.Read(z.entries[i], &c) || !Same(c, app.files[i])) return b = {}, c = {}, z = {}, fail(kBad);
            say(c.n, L"Android: checking the APK...");
        }
        const Str now = Digest(b.p, body, Str(reinterpret_cast<const char *>(b.p) + body + block.size(), cd.size()), end(body), [&](uint64_t n) { say(n, L"Android: checking the APK..."); });
        const bool good = now == digest && !std::memcmp(b.p + body, block.data(), block.size());
        b = {}, z = {};
        if (!good) return fail(kBad);
    }
    if (!MoveFileExW(part.c_str(), apk.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(L"The finished APK could not be put in place (is the old one open?):\n" + apk + L"\n" + Windows());
    pr(1000, L"Done.");
    return true;
}
}  // namespace bld
