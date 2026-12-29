// Exercise the hardware backend in a hidden window without touching Explorer.
// Run from the repository root after linking with src/scene.cpp, ole32 and windowscodecs.
#include "renderer.h"
#include <objbase.h>
#include <cstdio>

static bool Pump(Renderer* scene, HWND window, DWORD duration) {
    ULONGLONG end = GetTickCount64() + duration;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.hwnd == window && msg.message == WM_RENDER_ERROR) return false;
            if (msg.hwnd == window && msg.message == WM_TIMER)
                scene->Message(msg.message, msg.wParam, msg.lParam);
            else DispatchMessageW(&msg);
        }
        ULONGLONG now = GetTickCount64();
        if (now >= end) return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(end-now), QS_ALLINPUT);
    }
}

static bool Test(Renderer* scene, HWND w, const wchar_t* path) {
    if (!scene) return false;
    Options options;
    HRESULT hr = scene->Open(w, path, options);
    if (FAILED(hr)) {
        std::printf("Open failed: 0x%08lX\n", DWORD(hr));
        return false;
    }
    if (scene->Stats().frames || FAILED(scene->SetPlaying(true))) return false;
    const bool fluid = !lstrcmpW(path,L":turbulence");
    auto quiet = [&]() {
        auto a = scene->Stats();
        if (!Pump(scene,w,190)) return false;
        auto b = scene->Stats();
        return a.frames + a.dropped > 0 && a.frames == b.frames &&
               a.dropped == b.dropped && a.seconds == b.seconds;
    };
    if (fluid && !quiet()) return false;
    scene->Mouse(WM_MOUSEMOVE, 0, {240, 180});
    if (fluid) {
        if (!Pump(scene,w,60)) return false;
        scene->Mouse(WM_MOUSEMOVE, 0, {465, 240});
        scene->Mouse(WM_MOUSELEAVE, 0, {});
    }
    if (!Pump(scene, w, 550) || FAILED(scene->SetPlaying(false))) return false;
    const Statistics before = scene->Stats();
    if (!Pump(scene, w, 250)) return false;
    const Statistics paused = scene->Stats();
    SetWindowPos(w, nullptr, 0, 0, 800, 450, SWP_NOACTIVATE | SWP_NOZORDER);
    scene->Resize();
    if (FAILED(scene->SetPlaying(true))) return false;
    if (fluid) {
        if (!quiet()) return false;
        scene->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,{385,215});
    }
    if (!Pump(scene, w, 330)) return false;
    const Statistics after = scene->Stats();
    std::printf("frames=%llu/%llu/%llu elapsed=%.3f/%.3f/%.3f dropped=%llu\n",
                before.frames, paused.frames, after.frames, before.seconds, paused.seconds,
                after.seconds, after.dropped);
    // Some drivers report DXGI_STATUS_OCCLUDED for every hidden-window present.
    if (fluid) {
        if (!Pump(scene,w,9100) || !quiet()) return false;
        const auto asleep = scene->Stats();
        scene->Mouse(WM_MOUSEMOVE,0,{421,208});
        if (!Pump(scene,w,130) || scene->Stats().seconds <= asleep.seconds) return false;
    }
    return before.frames + before.dropped > 1 && paused.frames == before.frames &&
           paused.dropped == before.dropped && paused.seconds == before.seconds &&
           after.seconds > paused.seconds && after.seconds - paused.seconds < .55;
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    const wchar_t* paths[] = {L":turbulence", L":aurora", L":matrix", L":sunset",
                              L"examples/ripple.hlsl", L":starlight"};
    bool ok = true;
    for (auto path : paths) {
        HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
            L"STATIC", L"", WS_POPUP, 0, 0, 1280, 720, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Renderer* scene = CreateScene();
        if (!w || !SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA) || !Test(scene, w, path)) ok = false;
        delete scene;
        if (w) DestroyWindow(w);
    }
    CoUninitialize();
    return ok ? 0 : 1;
}
