// Standalone test host. Never sends commands to Explorer or changes wallpaper.
#include "../src/web.cpp"
#include "point_scene.h"
#include <roapi.h>
#include <cmath>
#include <cstdio>
#include <cwchar>

static Renderer* player;
static HRESULT error;
static bool web;
static double Seconds() {
    LARGE_INTEGER count, frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return double(count.QuadPart) / frequency.QuadPart;
}

// Give only the fluid solver a continuous 60 Hz stroke. No system pointer,
// desktop, capture or synthetic Win32 input is involved.
struct Stroke {
    HANDLE timer = nullptr;
    double origin = 0;
    unsigned samples = 0;
    void Move() {
        const double t = Seconds() - origin;
        const POINT pt{LONG(960 + 729 * std::sin(1.5*t)), LONG(540 + 378 * std::sin(3*t))};
        player->Mouse(WM_MOUSEMOVE,0,pt);
        ++samples;
        // Schedule by absolute time, skipping delayed samples without bursts.
        const double elapsed = Seconds() - origin;
        LARGE_INTEGER due;
        due.QuadPart = -1 - LONGLONG(((std::floor(elapsed*60)+1)/60 - elapsed) * 1e7);
        if (!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
            error = HRESULT_FROM_WIN32(GetLastError());
    }
    void Begin() {
        timer = CreateWaitableTimerExW(nullptr,nullptr,0x2 /* HIGH_RESOLUTION */,TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerW(nullptr,FALSE,nullptr);
        if (!timer) { error = HRESULT_FROM_WIN32(GetLastError()); return; }
        origin = Seconds();
        Move();
    }
    void Stop() {
        if (timer) { CancelWaitableTimer(timer); CloseHandle(timer); timer = nullptr; }
    }
    ~Stroke() { Stop(); }
};
static Stroke stroke;

static LRESULT CALLBACK WindowProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    if (msg == WM_RENDER_ERROR) error = (HRESULT)a;
    else if (player && (msg == WM_TIMER || (msg >= WM_APP + 100 && msg < WM_APP + 200)))
        player->Message(msg,a,b);
    else if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w,&ps);
        if (player) player->Paint(dc);
        EndPaint(w,&ps);
    } else return DefWindowProcW(w,msg,a,b);
    return 0;
}

static void DispatchPending() {
    MSG msg;
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

#ifdef WISPWALL_WEB
struct Counter final : ICoreWebView2ExecuteScriptCompletedHandler {
    LONG refs = 1;
    HRESULT result = E_PENDING;
    ULONGLONG frames = 0;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_ICoreWebView2ExecuteScriptCompletedHandler)
            return E_NOINTERFACE;
        *out = static_cast<ICoreWebView2ExecuteScriptCompletedHandler*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        result = FAILED(hr) ? hr : E_FAIL;
        if (SUCCEEDED(hr) && json && *json) {
            wchar_t* end = nullptr;
            frames = wcstoull(json,&end,10);
            if (!*end && frames) result = S_OK;
        }
        return S_OK;
    }
};

static HRESULT ReadCanvas(Statistics& s) {
    auto session = static_cast<Web*>(player)->session;
    if (!session->loaded || !session->view) return E_FAIL;
    static ULONGLONG lastDraws = 0;
    if (!session->playing) {
        // Never run JavaScript on a suspended page. Confirm WebView2 really
        // suspended it and hold the last observed draw count until resume.
        BOOL suspended = FALSE;
        if (FAILED(session->view->get_IsSuspended(&suspended)) || !suspended) return E_FAIL;
        s.frames = lastDraws;
        return S_OK;
    }
    ComPtr<Counter> counter;
    counter.Attach(new(std::nothrow) Counter);
    if (!counter) return E_OUTOFMEMORY;
    HRESULT hr = session->view->ExecuteScript(L"window.__wispDraws",counter.Get());
    if (FAILED(hr)) return hr;
    ULONGLONG limit = GetTickCount64() + 3000;
    while (counter->result == E_PENDING && SUCCEEDED(error) && GetTickCount64() < limit) {
        DispatchPending();
        if (counter->result == E_PENDING)
            MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_ALLINPUT);
    }
    if (FAILED(error)) return error;
    if (FAILED(counter->result)) return counter->result;
    s.frames = lastDraws = counter->frames;
    return S_OK;
}
#endif

static Statistics pump(unsigned ms, const char* phase, bool playing = true) {
    static double elapsed = 0;
    const double start = Seconds();
    ULONGLONG end = GetTickCount64()+ms;
    while (SUCCEEDED(error)) {
        DispatchPending();
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        DWORD wait = MsgWaitForMultipleObjects(stroke.timer ? 1 : 0, &stroke.timer, FALSE,
                                              DWORD(end-now), QS_ALLINPUT);
        if (wait == WAIT_FAILED) error = HRESULT_FROM_WIN32(GetLastError());
        if (stroke.timer && wait == WAIT_OBJECT_0) stroke.Move();
    }
    Statistics s = SUCCEEDED(error) ? player->Stats() : Statistics{};
#ifdef WISPWALL_WEB
    if (web && SUCCEEDED(error)) error = ReadCanvas(s);
#endif
    // Divide real draw/present deltas by playing wall time, even if a renderer
    // stalls or goes to sleep halfway through the active sample.
    if (playing) elapsed += Seconds() - start;
    const char* source = web ? (playing ? "canvas" : "suspended_snapshot") : "native";
    printf("%s hr=%08lx time=%.6f frames=%llu dropped=%llu renderer_s=%.6f moves=%u source=%s\n",
           phase,DWORD(error),elapsed,s.frames,s.dropped,s.seconds,stroke.samples,source);
    fflush(stdout);
    return s;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 7 || FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 2;
    web = *argv[1] != ':' && !point_scene::Is(argv[1]);
    const bool fluid = !wcscmp(argv[1],L":turbulence");
    Options options;
    if (!web || wcscmp(argv[2],L"default")) options.fps = _wtoi(argv[2]);
    options.scale = _wtoi(argv[3]);
    if (!options.fps || options.fps > 240 || options.scale < 25 || options.scale > 100) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"WispWallProbe";
    RegisterClassW(&wc);
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED, wc.lpszClassName,
        L"WispWall rendering probe",WS_POPUP,0,0,1920,1080,nullptr,nullptr,wc.hInstance,nullptr);
    if (!w || !SetLayeredWindowAttributes(w,0,255,LWA_ALPHA)) return 3;
    if (argc > 7 && !wcscmp(argv[7],L"--show"))
        SetWindowPos(w, HWND_BOTTOM,0,0,0,0,SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOSIZE);
    player = web ? CreateWeb() : !wcscmp(argv[1],L":pendulum") ? CreatePendulum() : CreateScene();
    if (!player) return 4;
    error = player->Open(w,argv[1],options);
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    if (fluid && SUCCEEDED(error)) stroke.Begin();
    Statistics start = pump(_wtoi(argv[4])*1000, "ready");
    Statistics end = pump(_wtoi(argv[5])*1000, "active");
    stroke.Stop();
    if (SUCCEEDED(error)) error = player->SetPlaying(false);
    Statistics paused = pump(700,"paused",false);
    Statistics still = pump(_wtoi(argv[6])*1000,"sleep",false);
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    if (fluid && SUCCEEDED(error)) stroke.Begin();
    Statistics after = pump(800, "resumed");
    stroke.Stop();
    Renderer* old = player;
    player = nullptr;
    delete old;
    DestroyWindow(w);
    RoUninitialize();
    return FAILED(error) || end.seconds <= start.seconds || end.frames <= start.frames ||
        still.seconds != paused.seconds || still.frames != paused.frames ||
        after.seconds <= still.seconds || after.frames <= still.frames;
}
