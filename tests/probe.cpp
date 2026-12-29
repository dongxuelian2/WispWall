// Standalone test host. Never sends commands to Explorer or changes wallpaper.
#include "../src/web.cpp"
#include <roapi.h>
#include <cstdio>
#include <cwchar>

static Renderer* player;
static HRESULT error;
static bool web;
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

static Statistics pump(unsigned ms, const char* phase) {
    ULONGLONG end = GetTickCount64()+ms;
    while (SUCCEEDED(error)) {
        MSG msg;
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(end-now), QS_ALLINPUT);
    }
    Statistics s = SUCCEEDED(error) ? player->Stats() : Statistics{};
#ifdef WISPWALL_WEB
    if (web && SUCCEEDED(error)) {
        auto session = static_cast<Web*>(player)->session;
        LPWSTR title = nullptr;
        if (session->view && SUCCEEDED(session->view->get_DocumentTitle(&title)) && title) {
            // The benchmark copy can expose its actual Canvas draw count.
            s.frames = wcstoull(title,nullptr,10);
            CoTaskMemFree(title);
        }
    }
#endif
    printf("%s hr=%08lx time=%.3f frames=%llu dropped=%llu\n", phase, DWORD(error), s.seconds,s.frames,s.dropped);
    fflush(stdout);
    return s;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 7 || FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 2;
    Options options;
    options.fps = _wtoi(argv[2]);
    options.scale = _wtoi(argv[3]);
    if (!options.fps || options.fps > 60 || options.scale < 25 || options.scale > 100) return 2;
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
    web = *argv[1] != ':';
    player = web ? CreateWeb() : !wcscmp(argv[1],L":pendulum") ? CreatePendulum() : CreateScene();
    if (!player) return 4;
    error = player->Open(w,argv[1],options);
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    Statistics start = pump(_wtoi(argv[4])*1000, "ready");
    Statistics end = pump(_wtoi(argv[5])*1000, "active");
    if (SUCCEEDED(error)) error = player->SetPlaying(false);
    Statistics paused = pump(700,"paused");
    Statistics still = pump(_wtoi(argv[6])*1000,"sleep");
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    Statistics after = pump(800, "resumed");
    Renderer* old = player;
    player = nullptr;
    delete old;
    DestroyWindow(w);
    RoUninitialize();
    return FAILED(error) || end.seconds <= start.seconds || (!web && end.frames <= start.frames) ||
        still.seconds != paused.seconds || still.frames != paused.frames || after.seconds <= still.seconds;
}
