// Hidden-window integration check for the pendulum's idle and wake paths.
// Link with src/pendulum.cpp. No simulated system input or desktop changes.
#include "renderer.h"
#include "pendulum.h"
#include <objbase.h>
#include <cstdio>

#ifdef WISPWALL_REST_PIXELS
// Build this test and src/pendulum.cpp with -DWISPWALL_REST_PIXELS to
// inspect the actual back buffer, before the time-dependent HUD is drawn.
#include <d2d1_1.h>
#include <wrl/client.h>
namespace {
constexpr UINT width = 1920, rows = 220;
DWORD pixels[width*rows], baseline[width*rows];
bool requested = false;
}

void InspectPendulumFrame(ID2D1RenderTarget* target) {
    if (!requested) return;
    using Microsoft::WRL::ComPtr;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1Bitmap1> copy;
    const auto format = target->GetPixelFormat();
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ |
        D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, 96, 96);
    // The entire strip lies below the maximum reach of either pendulum.
    const D2D1_RECT_U strip{0,1080-rows,width,1080};
    D2D1_MAPPED_RECT map{};
    if (format.format != DXGI_FORMAT_B8G8R8A8_UNORM ||
        FAILED(target->QueryInterface(IID_PPV_ARGS(&context))) ||
        FAILED(context->CreateBitmap({width,rows},nullptr,0,&props,&copy)) ||
        FAILED(copy->CopyFromRenderTarget(nullptr,target,&strip)) ||
        FAILED(copy->Map(D2D1_MAP_OPTIONS_READ,&map))) return;
    for (UINT y=0; y<rows; ++y)
        memcpy(pixels+y*width,map.bits+y*map.pitch,width*sizeof(DWORD));
    copy->Unmap();
    requested = false;
}
#endif

namespace {
bool Pump(HWND window, Renderer& scene, DWORD duration) {
    const ULONGLONG end = GetTickCount64() + duration;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.hwnd == window && msg.message == WM_RENDER_ERROR) return false;
            if (msg.hwnd == window && msg.message == WM_TIMER)
                scene.Message(msg.message, msg.wParam, msg.lParam);
            else DispatchMessageW(&msg);
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= end) return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(end-now), QS_ALLINPUT);
    }
}

bool Hover(HWND w, Renderer& scene, const char* phase, WPARAM buttons = 0) {
    auto input = [&](UINT message) {
        const auto before = scene.Stats().frames;
#ifdef WISPWALL_REST_PIXELS
        requested = true;
#endif
        scene.Mouse(message,buttons,{960,950});
        if (!Pump(w,scene,65) || scene.Stats().frames == before) return false;
#ifdef WISPWALL_REST_PIXELS
        if (requested) return false;
#endif
        return true;
    };
    if (!input(WM_MOUSELEAVE)) return false;
#ifdef WISPWALL_REST_PIXELS
    memcpy(baseline,pixels,sizeof(pixels));
#endif
    if (!input(WM_MOUSEMOVE)) return false;
#ifdef WISPWALL_REST_PIXELS
    unsigned brighter = 0, marker = 0;
    for (UINT i=0; i<ARRAYSIZE(pixels); ++i) {
        const int red = GetBValue(pixels[i]), green = GetGValue(pixels[i]);
        // Far to the left of the pointer only the grid can brighten.
        if (i%width < 240 && green > GetGValue(baseline[i])+4) ++brighter;
        if (i%width > 860 && i%width < 1060 && red > green+20 && red > 100) ++marker;
    }
    std::printf("%s: %u brighter grid pixels, %u pink marker pixels\n",phase,brighter,marker);
    if (!brighter || !marker) return false;
#else
    std::printf("%s: pointer woke renderer\n",phase);
#endif
    if (!input(WM_MOUSELEAVE)) return false;
#ifdef WISPWALL_REST_PIXELS
    if (memcmp(baseline,pixels,sizeof(pixels))) return false;
#endif
    return true;
}

bool Idle(HWND w, Renderer& scene, const char* phase) {
    if (!Pump(w, scene, 250)) return false;
    const Statistics start = scene.Stats();
    if (!Pump(w, scene, 2200)) return false;
    const Statistics end = scene.Stats();
    const auto frames = end.frames - start.frames;
    std::printf("%s: %llu frames in 2.2s, %llu dropped\n", phase, frames, end.dropped-start.dropped);
    return frames >= 2 && frames <= 3 && start.dropped == end.dropped;
}

bool Run(HWND w, Renderer& scene) {
    if (FAILED(scene.Open(w, L":pendulum", {60,100,120,false})) ||
        FAILED(scene.SetPlaying(true))) return false;
    constexpr double length = 1080*.26;
    const auto state = physics::initial();
    POINT initial{LONG(960 + length*(sin(state.a)+sin(state.b))),
                  LONG(1080*.22 + length*(cos(state.a)+cos(state.b)))};
    scene.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, initial);
    scene.Mouse(WM_MOUSEMOVE, MK_LBUTTON, {960,950});
    if (!Idle(w, scene, "held") || !Hover(w, scene, "held", MK_LBUTTON)) return false;
    // With both rods fully extended below the pivot and no throw impulse,
    // the simulation should recognize equilibrium, independently of freezing.
#ifdef WISPWALL_REST_PIXELS
    requested = true;
#endif
    scene.Mouse(WM_LBUTTONUP, 0, {960,950});
    if (!Idle(w, scene, "equilibrium")) return false;
#ifdef WISPWALL_REST_PIXELS
    // The release carried the last known coordinates after WM_MOUSELEAVE.
    // Neither the marker nor the grid highlight may become visible again.
    if (requested || memcmp(baseline,pixels,sizeof(pixels))) return false;
#endif
    scene.Mouse(WM_MOUSEMOVE,0,{420,900});
    if (!Pump(w,scene,65) || !Hover(w,scene,"equilibrium")) return false;
    scene.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, {960,LONG(1080*.74)});
    scene.Mouse(WM_MOUSEMOVE, MK_LBUTTON, {1300,680});
    if (!Pump(w, scene, 170)) return false;
    auto running = [&]() {
        const auto before = scene.Stats().frames;
        if (!Pump(w, scene, 600)) return false;
        const auto frames = scene.Stats().frames-before;
        std::printf("running: %llu frames in 0.6s\n", frames);
        return frames >= 10;
    };
    scene.Mouse(WM_LBUTTONUP, 0, {1300,680});
    if (!running()) return false;
    auto click = [&]() {
        scene.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, {240,750});
        scene.Mouse(WM_LBUTTONUP, 0, {240,750});
    };
    click();
    if (!Idle(w, scene, "frozen")) return false;
    if (!Hover(w,scene,"frozen")) return false;
    if (!Idle(w, scene, "frozen after pointer move")) return false;
    click();
    if (!running() || FAILED(scene.SetPlaying(false))) return false;
    const auto paused = scene.Stats();
    if (!Pump(w, scene, 1100)) return false;
    const auto end = scene.Stats();
    std::printf("host paused: %llu frames in 1.1s\n", end.frames-paused.frames);
    return paused.frames == end.frames && paused.seconds == end.seconds;
}
} // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        L"STATIC", L"", WS_POPUP, 0, 0, 1920, 1080, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Renderer* scene = CreatePendulum();
    bool ok = w && scene && SetLayeredWindowAttributes(w,0,255,LWA_ALPHA) && Run(w,*scene);
    delete scene;
    if (w) DestroyWindow(w);
    CoUninitialize();
    return ok ? 0 : 1;
}
