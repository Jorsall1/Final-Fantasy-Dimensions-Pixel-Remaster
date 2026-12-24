// main.cpp -- the builder's window; and, for tests, --cli --in <path> [--in ...] --out <dir> [--log <file>] [--pack <file>] without one.
// --cli also: --android (the APK too; exit code 5: only that failed), --android-pack <file>, --key-dir <dir>, --key <backup of a key to use>
// (--key-replace: also over another one), --key-backup <file>, --key-where (its place into the log, nothing else).
#include "apk.h"
#include "core.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>
using namespace bld;

namespace {
constexpr UINT kTick = WM_APP + 1, kScanned = WM_APP + 2, kBuilt = WM_APP + 3;
enum Id { kPickFiles = 100, kPickDir, kPickOut, kBuild, kPlay, kOpen, kApk, kKey, kAndroid };
HWND g_wnd, g_title, g_text, g_drop, g_need1, g_need2, g_outLabel, g_out, g_status, g_bar, g_btn[9];
HFONT g_font, g_big, g_bold;
Pack g_pack, g_app;
Sources g_src;
std::wstring g_target, g_why, g_say;
std::wstring g_keyDir, g_apk, g_apkWhy;  // g_apk: the APK just built; g_apkWhy: why there is none
bool g_appOk = false, g_newKey = false;
std::mutex g_mu;
std::atomic<int> g_permille{0};
bool g_packOk = false, g_busy = false, g_done = false, g_ok = false;
int g_dpi = 96;
int D(int v) { return MulDiv(v, g_dpi, 96); }

void Shot();
// The left side: the logo and the heroes, scaled once per size.
constexpr int kArt = 520, kHigh = 562;
Gdiplus::Image *g_logo, *g_heroes;
Gdiplus::Image *LoadPicture(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!r) return nullptr;
    IStream *s = SHCreateMemStream(static_cast<const BYTE *>(LockResource(LoadResource(nullptr, r))), SizeofResource(nullptr, r));
    return s ? Gdiplus::Image::FromStream(s) : nullptr;  // (the stream lives as long as the picture)
}
void PaintArt(HDC dc) {
    static HBITMAP cache = nullptr;
    static int at = 0;
    const int w = D(kArt), h = D(kHigh);
    HDC m = CreateCompatibleDC(dc);
    if (at != g_dpi) {
        if (cache) DeleteObject(cache);
        cache = CreateCompatibleBitmap(dc, w, h), at = g_dpi;
        SelectObject(m, cache);
        Gdiplus::Graphics g(m);
        g.Clear(Gdiplus::Color(255, 255, 255));
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        const auto put = [&](Gdiplus::Image *i, int cx, int y, int width) {
            if (i && i->GetWidth()) g.DrawImage(i, D(cx) - D(width) / 2, D(y), D(width), MulDiv(D(width), static_cast<int>(i->GetHeight()), static_cast<int>(i->GetWidth())));
        };
        put(g_heroes, 268, 177, 500), put(g_logo, 268, 31, 236);
    } else {
        SelectObject(m, cache);
    }
    BitBlt(dc, 0, 0, w, h, m, 0, 0, SRCCOPY);
    DeleteDC(m);
}
std::wstring g_shot;
bool g_shotBuild = false;
bool Ticked() { return SendMessageW(g_btn[kAndroid - 100], BM_GETCHECK, 0, 0) == BST_CHECKED; }
void Enable() {
    const bool ready = g_packOk && g_src.obb_state == State::Ok && g_src.res_state == State::Ok;
    for (int id : {kPickFiles, kPickDir, kPickOut}) EnableWindow(g_btn[id - 100], !g_busy && g_packOk);
    EnableWindow(g_btn[kBuild - 100], ready && !g_busy);
    ShowWindow(g_btn[kPlay - 100], g_done ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btn[kOpen - 100], g_done ? SW_SHOW : SW_HIDE);
    ShowWindow(g_bar, g_busy ? SW_SHOW : SW_HIDE);
    EnableWindow(g_btn[kAndroid - 100], g_appOk && !g_busy);
    ShowWindow(g_btn[kApk - 100], g_done && !g_apk.empty() ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btn[kKey - 100], !g_busy && Ticked() && HasKey(g_keyDir) ? SW_SHOW : SW_HIDE);
}
void Refresh() {
    const auto line = [](State st, const wchar_t *name) {
        const wchar_t *t = st == State::Ok ? L"\x2714  " : st == State::Missing ? L"\x25CB  " : L"\x2716  ";
        const wchar_t *e = st == State::Ok ? L"  -  found, version 1.2.0" : st == State::Missing ? L"  -  not found yet" : st == State::Bad ? L"  -  damaged or incomplete" : L"  -  not version 1.2.0";
        return std::wstring(t) + name + e;
    };
    SetWindowTextW(g_need1, line(g_src.res_state, L"base.apk").c_str());
    SetWindowTextW(g_need2, line(g_src.obb_state, L"split_asset_pack.apk").c_str());
    SetWindowTextW(g_out, g_target.c_str());
    SetWindowTextW(g_btn[kBuild - 100], IsGameFolder(g_target) ? L"Update the game" : L"Build the game");
    Enable();
}
void Status(const std::wstring &t) { SetWindowTextW(g_status, t.c_str()); }
// A backup of the signing key dropped into the window: taken; another key in its place only after a question, and that one is kept.
void TakeKey(const std::wstring &p) {
    std::wstring why;
    bool differs = false;
    g_ok = ImportKey(p, g_keyDir, false, &differs, &why);
    if (differs && MessageBoxW(g_wnd, L"This PC already has another signing key.\n\nUse the key from this file from now on? The present one is kept beside it under a dated name.\n\n"
                                      L"An installed game can only be updated with the key it was built with.", L"FFD PC Builder", MB_YESNO | MB_ICONQUESTION) == IDYES)
        g_ok = ImportKey(p, g_keyDir, true, &differs, &why);
    Status(g_ok ? L"The signing key from this file is now used for your APKs." : why);
    Enable();
}
void StartScan(std::vector<std::wstring> paths) {
    if (g_busy) return;
    for (size_t i = 0; i < paths.size();) {
        const std::wstring &p = paths[i];
        if (p.size() < 4 || _wcsicmp(p.c_str() + p.size() - 4, L".pem")) { ++i; continue; }
        TakeKey(p), paths.erase(paths.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (g_busy || !g_packOk || paths.empty()) return;
    g_busy = true, g_done = false, g_permille = 0;
    Status(L"Looking at your files...");
    SendMessageW(g_bar, PBM_SETMARQUEE, 1, 30);
    Enable();
    std::thread([paths] {
        Sources s = g_src;  // what was found before stays
        s.seen.clear(), s.version.clear(), s.other_app = false;
        if (s.obb_state != State::Ok) s.obb_state = State::Missing;
        if (s.res_state != State::Ok) s.res_state = State::Missing;
        Scan(paths, g_pack, &s);
        PostMessageW(g_wnd, kScanned, 0, reinterpret_cast<LPARAM>(new Sources(s)));
    }).detach();
}
void StartBuild() {
    const bool android = g_appOk && Ticked();
    g_busy = true, g_done = false, g_permille = 0, g_newKey = false;
    g_apk.clear(), g_apkWhy.clear();
    LONG_PTR st = GetWindowLongPtrW(g_bar, GWL_STYLE);
    SendMessageW(g_bar, PBM_SETMARQUEE, 0, 0);
    SetWindowLongPtrW(g_bar, GWL_STYLE, st & ~PBS_MARQUEE);
    SendMessageW(g_bar, PBM_SETRANGE32, 0, 1000);
    SendMessageW(g_bar, PBM_SETPOS, 0, 0);
    Enable();
    std::thread([android] {
        std::wstring why;
        const auto tell = [](int p, const std::wstring &t) {
            { std::lock_guard<std::mutex> l(g_mu); g_say = t; }
            if (g_permille.exchange(p) != p) PostMessageW(g_wnd, kTick, 0, 0);
        };
        // (with the APK the bar's first half is the PC version, the second half the APK)
        const bool ok = Build(g_pack, g_src, g_target, [&](int p, const std::wstring &t) { tell(android ? p / 2 : p, t); }, &why);
        if (ok && android) {
            const std::wstring apk = ApkFor(g_target);
            if (BuildApk(g_app, g_target, apk, g_keyDir, [&](int p, const std::wstring &t) { tell(500 + p / 2, t); }, &g_newKey, &g_apkWhy)) g_apk = apk;
        }
        { std::lock_guard<std::mutex> l(g_mu); g_why = why; }
        PostMessageW(g_wnd, kBuilt, ok, 0);
    }).detach();
}
std::vector<std::wstring> Pick(bool folder, bool many, const wchar_t *title) {
    std::vector<std::wstring> r;
    IFileOpenDialog *d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void **>(&d)))) return r;
    DWORD o = 0;
    d->GetOptions(&o);
    o |= FOS_FORCEFILESYSTEM;
    if (folder) o |= FOS_PICKFOLDERS;
    if (many) o |= FOS_ALLOWMULTISELECT;
    d->SetOptions(o);
    d->SetTitle(title);
    const COMDLG_FILTERSPEC f[] = {{L"Android game files", L"*.apk;*.apks;*.xapk;*.apkm;*.zip;*.obb"}, {L"All files", L"*.*"}};
    if (!folder) d->SetFileTypes(2, f);
    IShellItemArray *a = nullptr;
    if (SUCCEEDED(d->Show(g_wnd)) && SUCCEEDED(d->GetResults(&a))) {
        DWORD n = 0;
        a->GetCount(&n);
        for (DWORD i = 0; i < n; ++i) {
            IShellItem *it = nullptr;
            wchar_t *p = nullptr;
            if (SUCCEEDED(a->GetItemAt(i, &it))) {
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) r.push_back(p), CoTaskMemFree(p);
                it->Release();
            }
        }
        a->Release();
    }
    d->Release();
    return r;
}
std::wstring SaveAs(const wchar_t *title, const wchar_t *name) {
    std::wstring r;
    IFileSaveDialog *d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_ALL, IID_IFileSaveDialog, reinterpret_cast<void **>(&d)))) return r;
    DWORD o = 0;
    d->GetOptions(&o);
    d->SetOptions((o | FOS_FORCEFILESYSTEM) & ~static_cast<DWORD>(FOS_OVERWRITEPROMPT));  // (BackupKey never writes over a file)
    const COMDLG_FILTERSPEC f[] = {{L"Signing key", L"*.pem"}};
    d->SetFileTypes(1, f), d->SetDefaultExtension(L"pem"), d->SetTitle(title), d->SetFileName(name);
    IShellItem *it = nullptr;
    wchar_t *p = nullptr;
    if (SUCCEEDED(d->Show(g_wnd)) && SUCCEEDED(d->GetResult(&it))) {
        if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) r = p, CoTaskMemFree(p);
        it->Release();
    }
    d->Release();
    return r;
}
HWND Make(const wchar_t *cls, const wchar_t *text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_wnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    return h;
}
void Fonts() {
    const auto f = [](int px, int w) { return CreateFontW(-D(px), 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); };
    g_font = f(14, FW_NORMAL), g_big = f(22, FW_SEMIBOLD), g_bold = f(15, FW_SEMIBOLD);
}
void Layout() {
    const auto at = [](HWND h, int x, int y, int w, int t) { SetWindowPos(h, nullptr, D(x + kArt), D(y), D(w), D(t), SWP_NOZORDER | SWP_NOACTIVATE); };
    at(g_title, 24, 16, 560, 32), at(g_text, 24, 50, 560, 62);
    at(g_drop, 24, 118, 560, 74);
    at(g_btn[0], 24, 200, 130, 30), at(g_btn[1], 162, 200, 130, 30);
    at(g_need1, 24, 242, 560, 22), at(g_need2, 24, 266, 560, 22);
    at(g_outLabel, 24, 304, 300, 20), at(g_out, 24, 326, 444, 26), at(g_btn[2], 476, 324, 108, 30);
    at(g_btn[8], 24, 364, 270, 24), at(g_btn[6], 306, 361, 130, 30), at(g_btn[7], 446, 361, 138, 30);
    at(g_btn[3], 24, 400, 190, 38), at(g_btn[4], 224, 400, 150, 38), at(g_btn[5], 384, 400, 200, 38);
    at(g_bar, 224, 410, 360, 18), at(g_status, 24, 446, 560, 108);
}
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_DROPFILES: {
            std::vector<std::wstring> v;
            HDROP d = reinterpret_cast<HDROP>(w);
            for (UINT i = 0, n = DragQueryFileW(d, 0xffffffff, nullptr, 0); i < n; ++i) {
                std::wstring p(DragQueryFileW(d, i, nullptr, 0), 0);
                DragQueryFileW(d, i, p.data(), static_cast<UINT>(p.size() + 1));
                v.push_back(p);
            }
            DragFinish(d);
            StartScan(v);
            return 0;
        }
        case WM_COMMAND:
            switch (LOWORD(w)) {
                case kPickFiles: StartScan(Pick(false, true, L"Choose your FFD 1.2.0 files (base.apk and split_asset_pack.apk)")); break;
                case kPickDir: StartScan(Pick(true, false, L"Choose the folder with your FFD 1.2.0 files")); break;
                case kPickOut: {
                    const auto v = Pick(true, false, L"Where should the game go?");
                    if (!v.empty()) g_target = TargetFor(v[0]), g_done = false, Status(L""), Refresh();
                    break;
                }
                case kBuild: StartBuild(); break;
                case kPlay: ShellExecuteW(h, L"open", (g_target + L"\\ffd.exe").c_str(), nullptr, g_target.c_str(), SW_SHOWNORMAL); break;
                case kOpen: ShellExecuteW(h, L"open", g_target.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
                case kApk: ShellExecuteW(h, L"open", L"explorer.exe", (L"/select,\"" + g_apk + L"\"").c_str(), nullptr, SW_SHOWNORMAL); break;
                case kAndroid: Enable(); break;
                case kKey: {
                    std::wstring why;
                    const std::wstring to = SaveAs(L"Keep a copy of your signing key", L"FFD-android-signing-key.pem");
                    if (!to.empty()) g_ok = BackupKey(g_keyDir, to, &why), Status(g_ok ? L"Copied. To use it on another PC, drop the file into this window there." : why);
                    break;
                }
            }
            return 0;
        case kScanned: {
            std::unique_ptr<Sources> s(reinterpret_cast<Sources *>(l));
            g_src = *s, g_busy = false;
            const std::wstring e = Explain(g_src);
            g_ok = e.empty();
            Status(!e.empty() ? e : g_src.obb_state == State::Ok ? IsGameFolder(g_target) ? L"All files found. Ready to update the game there; your saves are kept." : L"All files found. Ready to build." : L"No Final Fantasy Dimensions files found there.");
            Refresh();
            return 0;
        }
        case kTick: {
            std::lock_guard<std::mutex> g(g_mu);
            SendMessageW(g_bar, PBM_SETPOS, static_cast<WPARAM>(g_permille.load()), 0);
            Status(g_say);
            return 0;
        }
        case kBuilt: {
            g_busy = false, g_done = w != 0, g_ok = w != 0 && g_apkWhy.empty();
            Refresh();
            std::wstring t = w ? L"Done. The game is ready to play. Your APK files were not changed." : g_why;
            if (w && !g_apkWhy.empty()) t += L"\nOnly the Android version was not built: " + g_apkWhy;
            if (w && !g_apk.empty())
                t += L"\nAndroid: copy " + g_apk.substr(g_apk.find_last_of(L'\\') + 1) + L" to your device and open it there; for an update, over the installed game. It needs a controller." +
                     (g_newKey ? L"\nA signing key was made for your APKs. Please keep a copy: without it, a later APK cannot update the game." : L"");
            Status(t);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            PaintArt(BeginPaint(h, &ps));
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(w);
            HWND c = reinterpret_cast<HWND>(l);
            SetBkMode(dc, TRANSPARENT);
            COLORREF k = RGB(30, 30, 40);
            const auto of = [](State s) { return s == State::Ok ? RGB(16, 124, 16) : s == State::Missing ? RGB(90, 90, 100) : RGB(196, 43, 28); };
            if (c == g_need1) k = of(g_src.res_state);
            if (c == g_need2) k = of(g_src.obb_state);
            if (c == g_status && !g_busy && !g_ok) k = RGB(196, 43, 28);
            SetTextColor(dc, k);
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
        case WM_CLOSE:
            if (g_busy && MessageBoxW(h, L"The game is still being built. Stop now?", L"FFD PC Builder", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            DestroyWindow(h);
            return 0;
        case WM_DPICHANGED: {
            g_dpi = HIWORD(w);
            const RECT *r = reinterpret_cast<RECT *>(l);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            Fonts();
            EnumChildWindows(h, [](HWND c, LPARAM) -> BOOL { return SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(c == g_title ? g_big : c == g_need1 || c == g_need2 || c == g_btn[3] ? g_bold : g_font), TRUE), TRUE; }, 0);
            Layout();
            InvalidateRect(h, nullptr, TRUE);
            return 0;
        }
        case WM_TIMER:
            if (g_busy) return 0;
            if (g_shotBuild) {
                g_shotBuild = false;
                if (IsWindowEnabled(g_btn[kBuild - 100])) return StartBuild(), 0;
            }
            if (static int idle = 0; idle++ < 2) return 0;  // (the last texts are painted by then)
            KillTimer(h, 1), Shot(), DestroyWindow(h);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
// Tests: --shot <file.bmp> [--in <path> ...] [--build <dir>]: the window far off the screen, its picture when idle, then it ends.
void Shot() {
    RECT r;
    GetWindowRect(g_wnd, &r);
    const int w = r.right - r.left, h = r.bottom - r.top;
    HDC s = GetDC(nullptr), m = CreateCompatibleDC(s);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void *px = nullptr;
    HBITMAP b = CreateDIBSection(m, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    SelectObject(m, b);
    PrintWindow(g_wnd, m, 0);  // (the window draws itself: the compositor's copy of a window off the screen lags on a busy PC)
    GdiFlush();
    const DWORD n = static_cast<DWORD>(w * h * 4);
    BITMAPFILEHEADER f{0x4d42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + n, 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    if (FILE *o = _wfopen(g_shot.c_str(), L"wb")) {
        std::fwrite(&f, sizeof f, 1, o), std::fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, o), std::fwrite(px, n, 1, o);
        std::fclose(o);
    }
    DeleteObject(b), DeleteDC(m), ReleaseDC(nullptr, s);
}
int Cli(int n, wchar_t **a) {
    std::vector<std::wstring> in;
    std::wstring out, log, pack = ExeDir() + L"\\game-files.pack", why;
    std::wstring app = ExeDir() + L"\\android-files.pack", keys = KeyDir(), key, copy;
    bool android = false, replace = false, made = false, differs = false, where = false;
    for (int i = 1; i < n; ++i) {
        const std::wstring k = a[i];
        if (k == L"--android") android = true;
        else if (k == L"--key-replace") replace = true;
        else if (k == L"--key-where") where = true;
        else if (i + 1 == n) break;
        else if (k == L"--android-pack") app = a[++i];
        else if (k == L"--key-dir") keys = a[++i];
        else if (k == L"--key") key = a[++i];
        else if (k == L"--key-backup") copy = a[++i];
        else if (k == L"--in") in.push_back(a[++i]);
        else if (k == L"--out") out = a[++i];
        else if (k == L"--log") log = a[++i];
        else if (k == L"--pack") pack = a[++i];
    }
    int code = 0;
    Sources s;
    if (where) why = KeyFile(keys);
    else if (!key.empty() && !ImportKey(key, keys, replace, &differs, &why)) code = 6;
    else if (!g_pack.Open(pack, &why)) code = 2;
    else if (Scan(in, g_pack, &s), s.obb_state != State::Ok || s.res_state != State::Ok) code = 3, why = Explain(s).empty() ? L"No Final Fantasy Dimensions files found there." : Explain(s);
    else if (!Build(g_pack, s, TargetFor(out), [](int, const std::wstring &) {}, &why)) code = 4;
    else if (const std::wstring to = TargetFor(out); android && (!OpenAndroidPack(app, &g_app, &why) || !BuildApk(g_app, to, ApkFor(to), keys, [](int, const std::wstring &) {}, &made, &why))) code = 5;
    if (!code && made) why = L"new key";
    if (!code && !copy.empty() && !BackupKey(keys, copy, &why)) code = 6;
    if (FILE *f = log.empty() ? nullptr : _wfopen(log.c_str(), L"wb")) std::fprintf(f, "%d\n%s\n", code, U8(why).c_str()), std::fclose(f);
    return code;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    int n = 0;
    wchar_t **a = CommandLineToArgvW(GetCommandLineW(), &n);
    if (n > 1 && !wcscmp(a[1], L"--cli")) return Cli(n, a);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX ic{sizeof ic, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&ic);
    Gdiplus::GdiplusStartupInput gi;
    ULONG_PTR gt = 0;
    Gdiplus::GdiplusStartup(&gt, &gi, nullptr);
    g_logo = LoadPicture(10), g_heroes = LoadPicture(11);
    g_dpi = static_cast<int>(GetDpiForSystem());
    WNDCLASSEXW c{};
    c.cbSize = sizeof c, c.lpfnWndProc = Proc, c.hInstance = inst, c.lpszClassName = L"FfdBuilder", c.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW)), c.hIcon = c.hIconSm = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassExW(&c);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r{0, 0, D(608 + kArt), D(kHigh)};
    AdjustWindowRectExForDpi(&r, style, FALSE, WS_EX_ACCEPTFILES, static_cast<UINT>(g_dpi));
    g_wnd = CreateWindowExW(WS_EX_ACCEPTFILES, L"FfdBuilder", L"FFD PC Builder 1.0.2", style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    Fonts();
    g_title = Make(L"STATIC", L"Final Fantasy Dimensions - PC Builder 1.0.2", 0, 0);
    SendMessageW(g_title, WM_SETFONT, reinterpret_cast<WPARAM>(g_big), TRUE);
    g_text = Make(L"STATIC", L"Makes the PC version, and an Android version if you tick the box, from your own copy of the Android game, version 1.2.0. It needs two files from your device: base.apk and split_asset_pack.apk (or one .apks, .xapk or .apkm file that holds both).", 0, 0);
    g_drop = Make(L"STATIC", L"Drop your files or their folder anywhere in this window", SS_CENTER | SS_CENTERIMAGE | WS_BORDER, 0);
    g_btn[0] = Make(L"BUTTON", L"Choose files...", WS_TABSTOP, kPickFiles), g_btn[1] = Make(L"BUTTON", L"Choose folder...", WS_TABSTOP, kPickDir);
    g_need1 = Make(L"STATIC", L"", 0, 0), g_need2 = Make(L"STATIC", L"", 0, 0);
    SendMessageW(g_need1, WM_SETFONT, reinterpret_cast<WPARAM>(g_bold), TRUE), SendMessageW(g_need2, WM_SETFONT, reinterpret_cast<WPARAM>(g_bold), TRUE);
    g_outLabel = Make(L"STATIC", L"The game will be put here:", 0, 0);
    g_out = Make(L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL | WS_BORDER, 0);
    g_btn[2] = Make(L"BUTTON", L"Change...", WS_TABSTOP, kPickOut), g_btn[3] = Make(L"BUTTON", L"Build the game", WS_TABSTOP | BS_DEFPUSHBUTTON, kBuild);
    SendMessageW(g_btn[3], WM_SETFONT, reinterpret_cast<WPARAM>(g_bold), TRUE);
    g_btn[4] = Make(L"BUTTON", L"Play", WS_TABSTOP, kPlay), g_btn[5] = Make(L"BUTTON", L"Open the game folder", WS_TABSTOP, kOpen);
    g_btn[6] = Make(L"BUTTON", L"Show the APK", WS_TABSTOP, kApk), g_btn[7] = Make(L"BUTTON", L"Back up the key...", WS_TABSTOP, kKey);
    g_btn[8] = Make(L"BUTTON", L"Also build the Android version (APK)", WS_TABSTOP | BS_AUTOCHECKBOX, kAndroid);
    g_bar = Make(PROGRESS_CLASSW, L"", PBS_MARQUEE, 0), g_status = Make(L"STATIC", L"", 0, 0);
    Layout();
    g_target = TargetFor(ExeDir() + L"\\FFD-pixel-remaster");
    std::wstring why;
    g_packOk = g_pack.Open(ExeDir() + L"\\game-files.pack", &why);
    std::wstring no;
    g_keyDir = KeyDir(), g_appOk = OpenAndroidPack(ExeDir() + L"\\android-files.pack", &g_app, &no);
    Refresh();
    Status(why.empty() ? no : why);
    std::vector<std::wstring> in;
    for (int i = 1; i < n; ++i) {
        if (!wcscmp(a[i], L"--android") && g_appOk) SendMessageW(g_btn[kAndroid - 100], BM_SETCHECK, BST_CHECKED, 0);
        if (!wcscmp(a[i], L"--key-dir") && i + 1 < n) g_keyDir = a[i + 1];
    }
    for (int i = 1; i + 1 < n; ++i) {
        const std::wstring k = a[i];
        if (k == L"--shot") g_shot = a[i + 1];
        else if (k == L"--in") in.push_back(a[i + 1]);
        else if (k == L"--build") g_target = TargetFor(a[i + 1]), g_shotBuild = true, Refresh();
    }
    if (!g_shot.empty()) {
        SetWindowPos(g_wnd, nullptr, -12000, -12000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowLongPtrW(g_wnd, GWL_EXSTYLE, GetWindowLongPtrW(g_wnd, GWL_EXSTYLE) | WS_EX_TOOLWINDOW);
        ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
        StartScan(in);
        SetTimer(g_wnd, 1, 600, nullptr);
    } else {
        ShowWindow(g_wnd, show);
    }
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(g_wnd, &m)) TranslateMessage(&m), DispatchMessageW(&m);
    return 0;
}
