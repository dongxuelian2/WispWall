// Exercise the hardware backend in a hidden window without touching Explorer.
// Run from the repository root after linking with src/scene.cpp, ole32 and windowscodecs.
#include "renderer.h"
#include "point_scene.h"
#include <objbase.h>
#include <cstdio>
#include <strsafe.h>

// One generic instance tests the external format without shipping a design.
struct Sample {
    wchar_t path[MAX_PATH]{};
    bool Write() {
        constexpr char shader[]=
            "float4 VS(uint i:SV_VertexID,float4 a:A,float4 b:B):SV_Position {"
            "return float4(a.xy + b.xy * float2(i&1,i>>1),0,1);}"
            "float4 PS():SV_Target {return float4(1,1,1,.4);}";
        constexpr point_scene::Header header{{'W','W','P','1'},1,sizeof(shader)-1,1,1,0,1,1,1,1,.01f};
        constexpr float point[8]={-.25f,-.25f,0,0,.5f,.5f,0,0};
        wchar_t dir[MAX_PATH],candidate[MAX_PATH];
        if(!GetTempPathW(MAX_PATH,dir) ||
           FAILED(StringCchPrintfW(candidate,MAX_PATH,L"%lsWispScene-%lu-%llu.wwp",dir,
                                    GetCurrentProcessId(),GetTickCount64()))) return false;
        HANDLE file=CreateFileW(candidate,GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
        if(file==INVALID_HANDLE_VALUE) return false;
        StringCchCopyW(path,MAX_PATH,candidate);
        auto write=[&](const void* data,DWORD size) {
            DWORD n;
            return WriteFile(file,data,size,&n,nullptr) && n==size;
        };
        bool ok=write(&header,sizeof(header)) && write(point,sizeof(point)) && write(shader,sizeof(shader)-1);
        CloseHandle(file);
        return ok;
    }
    ~Sample() { if(*path) DeleteFileW(path); }
};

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
    Sample sample;
    if (!sample.Write()) return 3;
    const wchar_t* paths[] = {L":turbulence", L":aurora", L":matrix", L":sunset",
                              L"examples/ripple.hlsl", L":starlight",sample.path};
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
