// capture_probe.cpp -- what a screen recorder sees of the game (PHASE2.md T13). Starts a program and records the screen meanwhile in
// the three ways recorders use: DXGI Desktop Duplication, Windows Graphics Capture of the screen, and of the program's window.
// Prints for each: the frames, how many differ from the one before, the longest time without a new picture, the lost accesses
// ("DXGI_ERROR_ACCESS_LOST": the display switched over; OBS is black for 3 s after each), and writes thumbnails (<out>.<name>.thumbs:
// u32 ms, w, h, BGRA) for tools/win/capture_sheet.py. Nothing is installed, changed or sent; no user file is touched.
//
// usage: capture_probe.exe --who                                        (who is in front, how long the PC has been idle)
//        capture_probe.exe <out> <seconds> <focus: ms,ms,..|-> <program> [args...]
//   focus: at each of these times the front changes: to a small window of this program, then back to the game, and so on.
#include <initguid.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.graphics.directx.direct3d11.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace d3 = ABI::Windows::Graphics::DirectX::Direct3D11;

// Windows.Graphics.Capture's interfaces as far as they are used here (mingw's header has only the session).
struct Size32 {
    INT32 Width, Height;
};
namespace cap {
const GUID kItem = {0x79C3F95B, 0x31F7, 0x4EC2, {0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60}};
const GUID kPoolStatics2 = {0x589B103F, 0x6BBC, 0x5DF5, {0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5}};
struct Item : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DisplayName(HSTRING *) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(Size32 *) = 0;
};
struct Frame : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Surface(IInspectable **) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SystemRelativeTime(INT64 *) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ContentSize(Size32 *) = 0;
};
struct Session : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE StartCapture() = 0;
};
struct Pool : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Recreate(d3::IDirect3DDevice *, INT32, INT32, Size32) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetNextFrame(Frame **) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameArrived(IUnknown *, INT64 *) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameArrived(INT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCaptureSession(Item *, Session **) = 0;
};
struct PoolStatics2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFreeThreaded(d3::IDirect3DDevice *, INT32, INT32, Size32, Pool **) = 0;
};
}  // namespace cap
static const GUID kItemInterop = {0x3628E81B, 0x3CAC, 0x4C60, {0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56}};
static const GUID kDxgiAccess = {0xA9B3D012, 0x3DF2, 0x4EE3, {0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1}};
struct ItemInterop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateForWindow(HWND, REFIID, void **) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateForMonitor(HMONITOR, REFIID, void **) = 0;
};
struct DxgiAccess : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID, void **) = 0;
};

static ULONGLONG g_t0;
static std::atomic<bool> g_stop{false};
static std::atomic<HWND> g_game{nullptr};
static DWORD g_pid = 0;
static int Ms() { return static_cast<int>(GetTickCount64() - g_t0); }

// One recorder's books.
struct Books {
    const char *name;
    ID3D11Device *dev = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    ID3D11Texture2D *part = nullptr, *whole = nullptr;
    UINT ww = 0, wh = 0;
    FILE *thumbs = nullptr;
    uint64_t last = 0;
    int frames = 0, changed = 0, lost = 0, t_last = 0, t_thumb = -1000, first = -1;
    std::vector<std::pair<int, int>> still;  // (from, to) without a new picture, 400 ms and more
    std::string notes, base;
    bool shot = false;

    Books(const char *n, const std::string &out, ID3D11Device *d) : name(n), dev(d), base(out + "." + n) {
        d->GetImmediateContext(&ctx);
        thumbs = std::fopen((out + "." + n + ".thumbs").c_str(), "wb");
    }
    void Note(const char *what) { notes += " " + std::string(what) + "@" + std::to_string(Ms()); }
    ID3D11Texture2D *Staging(UINT w, UINT h, DXGI_FORMAT f) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w, d.Height = h, d.MipLevels = d.ArraySize = 1, d.Format = f, d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_STAGING, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D *t = nullptr;
        dev->CreateTexture2D(&d, nullptr, &t);
        return t;
    }
    void Frame(ID3D11Texture2D *tex) {
        D3D11_TEXTURE2D_DESC d;
        tex->GetDesc(&d);
        const UINT pw = d.Width < 480 ? d.Width : 480, ph = d.Height < 320 ? d.Height : 320;
        if (!part) part = Staging(480, 320, d.Format);
        const D3D11_BOX box{(d.Width - pw) / 2, (d.Height - ph) / 2, 0, (d.Width + pw) / 2, (d.Height + ph) / 2, 1};
        ctx->CopySubresourceRegion(part, 0, 0, 0, 0, tex, 0, &box);
        D3D11_MAPPED_SUBRESOURCE m;
        uint64_t h = 1469598103934665603ull;
        if (part && SUCCEEDED(ctx->Map(part, 0, D3D11_MAP_READ, 0, &m))) {
            for (UINT y = 0; y < ph; y += 2) {
                const auto *p = reinterpret_cast<const uint32_t *>(static_cast<const char *>(m.pData) + y * m.RowPitch);
                for (UINT x = 0; x < pw; x += 2) h = (h ^ (p[x] & 0xffffff)) * 1099511628211ull;
            }
            ctx->Unmap(part, 0);
        }
        const int t = Ms();
        ++frames;
        if (h != last) {
            if (t - t_last >= 400) still.push_back({t_last, t});
            last = h, t_last = t, ++changed;
            if (first < 0) first = t;
        }
        if (t - t_thumb < 250) return;
        t_thumb = t;
        if (!whole || ww != d.Width || wh != d.Height) {
            if (whole) whole->Release();
            whole = Staging(ww = d.Width, wh = d.Height, d.Format);
        }
        ctx->CopyResource(whole, tex);
        if (!whole || FAILED(ctx->Map(whole, 0, D3D11_MAP_READ, 0, &m))) return;
        const uint32_t w = 320, hh = 180, head[3] = {static_cast<uint32_t>(t), w, hh};
        std::vector<uint32_t> px(w * hh);
        for (uint32_t y = 0; y < hh; ++y)
            for (uint32_t x = 0; x < w; ++x)
                px[y * w + x] = reinterpret_cast<const uint32_t *>(static_cast<const char *>(m.pData) + (y * 2 + 1) * wh / (2 * hh) * m.RowPitch)[(x * 2 + 1) * ww / (2 * w)];
        // CAPTURE_SHOT_MS=<ms>: the first whole picture from then on, as it is (<out>.<name>.full: u32 w, h, BGRA).
        static const int shot_ms = std::getenv("CAPTURE_SHOT_MS") ? std::atoi(std::getenv("CAPTURE_SHOT_MS")) : 0;
        if (shot_ms > 0 && !shot && t >= shot_ms) {
            shot = true;
            if (FILE *f = std::fopen((base + ".full").c_str(), "wb")) {
                const uint32_t wh2[2] = {ww, wh};
                std::fwrite(wh2, 4, 2, f);
                for (UINT y = 0; y < wh; ++y) std::fwrite(static_cast<const char *>(m.pData) + y * m.RowPitch, 4, ww, f);
                std::fclose(f);
            }
        }
        ctx->Unmap(whole, 0);
        std::fwrite(head, 4, 3, thumbs);
        std::fwrite(px.data(), 4, px.size(), thumbs);
    }
    void End() {
        const int t = Ms();
        if (t - t_last >= 400) still.push_back({t_last, t});
        std::printf("%s: %d frames, %d new pictures, first at %d ms, lost %d;%s still:", name, frames, changed, first, lost, notes.c_str());
        for (const auto &s : still) std::printf(" %d-%d", s.first, s.second);
        std::printf("\n");
        if (thumbs) std::fclose(thumbs);
    }
};

static bool MakeDevice(HMONITOR mon, ID3D11Device **dev, IDXGIOutput1 **out) {
    IDXGIFactory1 *f = nullptr;
    CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void **>(&f));
    IDXGIAdapter1 *a = nullptr;
    for (UINT i = 0; f && f->EnumAdapters1(i, &a) == S_OK; ++i) {
        IDXGIOutput *o = nullptr;
        for (UINT k = 0; a->EnumOutputs(k, &o) == S_OK; ++k) {
            DXGI_OUTPUT_DESC d;
            o->GetDesc(&d);
            if (d.Monitor != mon) continue;
            if (FAILED(D3D11CreateDevice(a, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, dev, nullptr, nullptr))) return false;
            if (out) o->QueryInterface(IID_IDXGIOutput1, reinterpret_cast<void **>(out));
            else {
                DXGI_ADAPTER_DESC1 ad;
                a->GetDesc1(&ad);
                std::printf("screen: %ldx%ld on %ls\n", d.DesktopCoordinates.right - d.DesktopCoordinates.left, d.DesktopCoordinates.bottom - d.DesktopCoordinates.top, ad.Description);
            }
            return true;
        }
    }
    return false;
}

static void Duplication(std::string out, HMONITOR mon) {
    ID3D11Device *dev = nullptr;
    IDXGIOutput1 *o = nullptr;
    if (!MakeDevice(mon, &dev, &o)) return;
    Books b("dxgi", out, dev);
    FILE *times = std::fopen((out + ".dxgi.times").c_str(), "w");
    if (times) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        std::fprintf(times, "freq %lld\n", static_cast<long long>(f.QuadPart));
    }
    IDXGIOutputDuplication *dup = nullptr;
    while (!g_stop) {
        if (!dup && FAILED(o->DuplicateOutput(dev, &dup))) {
            dup = nullptr;
            Sleep(20);
            continue;
        }
        DXGI_OUTDUPL_FRAME_INFO info;
        IDXGIResource *res = nullptr;
        const HRESULT hr = dup->AcquireNextFrame(100, &info, &res);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) continue;
        if (FAILED(hr)) {
            ++b.lost;
            b.Note("lost");
            dup->Release();
            dup = nullptr;
            continue;
        }
        ID3D11Texture2D *t = nullptr;
        if (info.LastPresentTime.QuadPart != 0 && SUCCEEDED(res->QueryInterface(IID_ID3D11Texture2D, reinterpret_cast<void **>(&t)))) {
            const int before = b.changed;
            b.Frame(t);
            t->Release();
            // T62 (Milestone 173): every picture Windows put on the screen -- the present's counter value (QueryPerformanceCounter, the
            // game's clock too), the presents it stands for (AccumulatedFrames: more than 1 = the duplication saw only the last) and
            // whether it differs from the one before (<out>.dxgi.times: "ms counter frames changed").
            if (times) std::fprintf(times, "%d %lld %u %d\n", Ms(), static_cast<long long>(info.LastPresentTime.QuadPart), info.AccumulatedFrames, b.changed != before ? 1 : 0);
        }
        res->Release();
        dup->ReleaseFrame();
    }
    b.End();
    if (times) std::fclose(times);
}

static void GraphicsCapture(std::string out, HMONITOR mon, bool window) {
    RoInitialize(RO_INIT_MULTITHREADED);
    ID3D11Device *dev = nullptr;
    if (!MakeDevice(mon, &dev, nullptr)) return;
    Books b(window ? "wgc-window" : "wgc-screen", out, dev);
    while (window && !g_game && !g_stop) Sleep(20);
    if (g_stop) return b.End();
    using Make = HRESULT(WINAPI *)(IDXGIDevice *, IInspectable **);
    const auto make = reinterpret_cast<Make>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("d3d11.dll"), "CreateDirect3D11DeviceFromDXGIDevice")));
    const auto factory = [](const wchar_t *cls, const GUID &iid, void **p) {
        HSTRING s;
        WindowsCreateString(cls, static_cast<UINT32>(wcslen(cls)), &s);
        const HRESULT r = RoGetActivationFactory(s, iid, p);
        WindowsDeleteString(s);
        return r;
    };
    IDXGIDevice *dx = nullptr;
    IInspectable *insp = nullptr;
    d3::IDirect3DDevice *rt = nullptr;
    ItemInterop *io = nullptr;
    cap::Item *item = nullptr;
    cap::PoolStatics2 *ps = nullptr;
    cap::Pool *pool = nullptr;
    cap::Session *ses = nullptr;
    HRESULT hr = dev->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&dx));
    if (SUCCEEDED(hr)) hr = make(dx, &insp);
    if (SUCCEEDED(hr)) hr = insp->QueryInterface(__uuidof(d3::IDirect3DDevice), reinterpret_cast<void **>(&rt));
    if (SUCCEEDED(hr)) hr = factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", kItemInterop, reinterpret_cast<void **>(&io));
    if (SUCCEEDED(hr)) hr = window ? io->CreateForWindow(g_game, cap::kItem, reinterpret_cast<void **>(&item))
                                   : io->CreateForMonitor(mon, cap::kItem, reinterpret_cast<void **>(&item));
    if (SUCCEEDED(hr)) hr = factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", cap::kPoolStatics2, reinterpret_cast<void **>(&ps));
    Size32 size{};
    if (SUCCEEDED(hr)) hr = item->get_Size(&size);
    const auto fmt = INT32{87};  // B8G8R8A8UIntNormalized
    if (SUCCEEDED(hr)) hr = ps->CreateFreeThreaded(rt, fmt, 3, size, &pool);
    if (SUCCEEDED(hr)) hr = pool->CreateCaptureSession(item, &ses);
    if (SUCCEEDED(hr)) hr = ses->StartCapture();
    if (FAILED(hr)) std::printf("%s: cannot start (%08lx)\n", b.name, static_cast<unsigned long>(hr));
    while (SUCCEEDED(hr) && !g_stop) {
        cap::Frame *f = nullptr;
        if (FAILED(pool->TryGetNextFrame(&f)) || !f) {
            Sleep(1);
            continue;
        }
        Size32 now{};
        f->get_ContentSize(&now);
        IInspectable *s = nullptr;
        DxgiAccess *acc = nullptr;
        ID3D11Texture2D *t = nullptr;
        if (SUCCEEDED(f->get_Surface(&s)) && SUCCEEDED(s->QueryInterface(kDxgiAccess, reinterpret_cast<void **>(&acc))) &&
            SUCCEEDED(acc->GetInterface(IID_ID3D11Texture2D, reinterpret_cast<void **>(&t))))
            b.Frame(t);
        if (t) t->Release();
        if (acc) acc->Release();
        if (s) s->Release();
        f->Release();
        if (now.Width != size.Width || now.Height != size.Height) {
            size = now;
            b.Note(("size " + std::to_string(size.Width) + "x" + std::to_string(size.Height)).c_str());
            pool->Recreate(rt, fmt, 3, size);
        }
    }
    b.End();
}

static BOOL CALLBACK FindGame(HWND h, LPARAM) {
    DWORD pid = 0;
    char cls[32] = "";
    GetWindowThreadProcessId(h, &pid);
    GetClassNameA(h, cls, sizeof cls);
    if (pid == g_pid && IsWindowVisible(h) && std::string(cls) == "SDL_app") g_game = h;
    return TRUE;
}

static void Front(HWND to) {
    const DWORD me = GetCurrentThreadId(), other = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    AttachThreadInput(me, other, TRUE);
    BringWindowToTop(to);
    SetForegroundWindow(to);
    AttachThreadInput(me, other, FALSE);
}

static int Who() {
    LASTINPUTINFO li{sizeof li, 0};
    GetLastInputInfo(&li);
    DWORD pid = 0;
    const HWND h = GetForegroundWindow();
    GetWindowThreadProcessId(h, &pid);
    char path[MAX_PATH] = "?";
    DWORD n = sizeof path;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        QueryFullProcessImageNameA(p, 0, path, &n);
        CloseHandle(p);
    }
    RECT r{};
    GetWindowRect(h, &r);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi);
    const bool full = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
    std::printf("front: %s%s; idle %lu s; %d screens\n", path, full ? " (full screen)" : "", (GetTickCount() - li.dwTime) / 1000, GetSystemMetrics(SM_CMONITORS));
    return 0;
}

int main(int argc, char **argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc > 1 && std::string(argv[1]) == "--who") return Who();
    if (argc < 5) return 2;
    const std::string out = argv[1];
    const int seconds = std::atoi(argv[2]);
    std::vector<int> focus;
    for (const char *p = argv[3]; *p && *p != '-';) {
        focus.push_back(std::atoi(p));
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    std::string cmd;
    for (int i = 4; i < argc; ++i) cmd += (i > 4 ? " \"" : "\"") + std::string(argv[i]) + "\"";
    const HMONITOR mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    timeBeginPeriod(1);
    g_t0 = GetTickCount64();
    // (CAPTURE_DXGI_ONLY=1, T62: Desktop Duplication alone -- the two capture sessions' own GPU work kept off a frame-time measurement)
    const bool only = std::getenv("CAPTURE_DXGI_ONLY") != nullptr;
    std::thread a(Duplication, out, mon), b, c;
    if (!only) b = std::thread(GraphicsCapture, out, mon, false), c = std::thread(GraphicsCapture, out, mon, true);
    Sleep(1000);
    const HWND mine = CreateWindowA("STATIC", "capture probe", WS_OVERLAPPEDWINDOW, 100, 100, 320, 200, nullptr, nullptr, nullptr, nullptr);
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        std::printf("cannot start %s (%lu)\n", cmd.c_str(), GetLastError());
        std::exit(1);
    }
    g_pid = pi.dwProcessId;
    std::printf("started at %d ms\n", Ms());
    const int end = Ms() + seconds * 1000, base = Ms();
    size_t next = 0;
    bool told = false;
    while (Ms() < end && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        if (!g_game) {
            EnumWindows(FindGame, 0);
            if (g_game && GetForegroundWindow() != g_game) Front(g_game);  // (a game started by a program in the back)
        }
        if (g_game && !told && Ms() - base > 1500) {
            RECT r;
            GetWindowRect(g_game, &r);
            std::printf("window: (%ld,%ld)-(%ld,%ld) style %08lx, in front %d\n", r.left, r.top, r.right, r.bottom,
                        static_cast<unsigned long>(GetWindowLongPtrA(g_game, GWL_STYLE)), GetForegroundWindow() == g_game);
            told = true;
        }
        if (static RECT old{}; g_game && told) {  // (Esc: another place)
            RECT r;
            GetWindowRect(g_game, &r);
            if (old.right != 0 && !EqualRect(&r, &old))
                std::printf("window at %d ms: (%ld,%ld)-(%ld,%ld) style %08lx\n", Ms(), r.left, r.top, r.right, r.bottom,
                            static_cast<unsigned long>(GetWindowLongPtrA(g_game, GWL_STYLE)));
            old = r;
        }
        if (next < focus.size() && Ms() - base >= focus[next]) {
            const HWND to = next % 2 == 0 ? mine : g_game.load();
            if (to == mine) ShowWindow(mine, SW_SHOWNORMAL);
            Front(to);
            if (to != mine) ShowWindow(mine, SW_HIDE);
            Sleep(100);
            std::printf("focus -> %s at %d ms: %s\n", to == mine ? "another window" : "the game", Ms(), GetForegroundWindow() == to ? "ok" : "REFUSED");
            ++next;
        }
        Sleep(5);
    }
    DWORD code = STILL_ACTIVE;
    if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) {
        PostMessageA(g_game, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    }
    GetExitCodeProcess(pi.hProcess, &code);
    std::printf("ended at %d ms, exit code %lu\n", Ms(), code);
    g_stop = true;
    a.join();
    if (b.joinable()) b.join();
    if (c.joinable()) c.join();
    std::fflush(stdout);
    ExitProcess(0);  // (the recorders' objects go with the process)
}
