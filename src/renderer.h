#pragma once
#include <windows.h>

struct Options {
    unsigned fps = 60;          // scene frames per second
    unsigned scale = 100;       // scene resolution, percent per axis
    unsigned inputHz = 120;     // max mouse move updates per second
    bool audio = false;         // loopback, scenes only
};

struct Statistics {
    ULONGLONG frames = 0;
    ULONGLONG dropped = 0;
    double seconds = 0;
};

constexpr UINT WM_RENDER_ERROR = WM_APP + 30; // wParam = HRESULT
// Private renderer messages: WM_APP + 100 .. WM_APP + 199.
// Renderer timers may use any nonzero ID on the wallpaper HWND.
struct Renderer {
    // STA. The host owns the window and path until the renderer is deleted.
    // Start paused and use SetPlaying(true) to start or resume.
    virtual HRESULT Open(HWND window, const wchar_t* path, const Options& options) = 0;
    virtual HRESULT SetPlaying(bool playing) = 0;
    virtual void Resize() = 0;
    virtual void Paint(HDC) {}
    virtual void Message(UINT, WPARAM, LPARAM) {}
    virtual void Mouse(UINT, WPARAM, POINT) {} // client pixels, desktop background only
    virtual Statistics Stats() { return {}; }
    virtual ~Renderer() = default;
};

Renderer* CreateVideo();
Renderer* CreateAnimation();
Renderer* CreateWeb();
Renderer* CreateScene();
Renderer* CreatePendulum();
Renderer* CreateElements();
