#include "renderer.h"
#include <roapi.h>
#include <cstdio>
#include <cwchar>

static Renderer* player;
static HRESULT error;
static LRESULT CALLBACK WindowProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    if (msg == WM_RENDER_ERROR) error = (HRESULT)a;
    else if (player && (msg == WM_TIMER || (msg >= WM_APP + 100 && msg < WM_APP + 200)))
        player->Message(msg, a, b);
    else if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        if (player) player->Paint(dc);
        EndPaint(w, &ps);
    } else return DefWindowProcW(w, msg, a, b);
    return 0;
}

static Statistics sample(DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms;
    while (SUCCEEDED(error)) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(end - now), QS_ALLINPUT);
    }
    Statistics stats = SUCCEEDED(error) ? player->Stats() : Statistics{};
    printf("hr=%08lx frames=%llu dropped=%llu time=%.3f\n", (DWORD)error, stats.frames, stats.dropped, stats.seconds);
    fflush(stdout);
    return stats;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"WispWallPlaybackTest";
    RegisterClassW(&wc);
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, wc.lpszClassName,
        L"WispWall rendering test", WS_POPUP, 0, 0, 1280, 720, nullptr, nullptr, instance, nullptr);
    if (!w) return 3;
    SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
    if (argc > 2 && !wcscmp(argv[2], L"--show"))
        SetWindowPos(w, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);
    wchar_t path[1024];
    GetFullPathNameW(argv[1], ARRAYSIZE(path), path, nullptr);
    player = CreateVideo();
    error = player->Open(w, path, {});
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    // Detect the actual timestamp wrap. The generated fixture is three seconds
    // long, but a real wallpaper can run well past the old five-second cutoff.
    const ULONGLONG deadline = GetTickCount64() + 22000;
    Statistics before{};
    bool looped = false;
    while (SUCCEEDED(error) && GetTickCount64() < deadline) {
        Statistics next = sample(250);
        if (before.frames && next.seconds + .1 < before.seconds) {
            looped = true;
            break;
        }
        before = next;
    }
    if (SUCCEEDED(error)) error = player->SetPlaying(false);
    Statistics paused = sample(500);
    Statistics still = sample(1200);
    if (SUCCEEDED(error)) error = player->SetPlaying(true);
    Statistics after = sample(850);
    auto old = player;
    player = nullptr;
    delete old;
    DestroyWindow(w);
    RoUninitialize();
    return FAILED(error) || !before.frames || !looped ||
           paused.frames != still.frames || still.seconds != paused.seconds || after.frames == still.frames;
}
