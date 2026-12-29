// Interactive preview in a normal window. No Explorer integration or settings changes.
#include "renderer.h"
#include <windowsx.h>
#include <objbase.h>

namespace {
struct Slide {
    UINT key;
    UINT duration;
    Renderer* (*create)();
    const wchar_t* path;
    const wchar_t* title;
};

constexpr Slide slides[] = {
    {'2', 15000, CreateScene, L":turbulence",
     L"WispWall  ·  湍流    移动鼠标或点击激起涡流    |    1 双摆   2 湍流   3 星屑   Esc 退出"},
    {'3', 8000, CreateScene, L":starlight",
     L"WispWall  ·  星屑    移动鼠标拨开星屑    |    1 双摆   2 湍流   3 星屑   Esc 退出"},
    {'1', 12000, CreatePendulum, L":pendulum",
     L"WispWall  ·  双摆    拖动摆球，点击时钟查看数据    |    1 双摆   2 湍流   3 星屑   Esc 退出"}
};
constexpr UINT_PTR advance = 9241;
Renderer* player = nullptr;
unsigned current = 0;
POINT cursor{};
bool tracking = false;
int result = 0;

void Stop(HWND window) {
    KillTimer(window, advance);
    Renderer* old = player;
    player = nullptr;
    if (GetCapture() == window) ReleaseCapture();
    delete old;
}

void Start(HWND window, unsigned index) {
    if (index == ARRAYSIZE(slides)) {
        DestroyWindow(window);
        return;
    }
    Stop(window);
    current = index;
    const Slide& slide = slides[index];
    SetWindowTextW(window, slide.title);
    Renderer* next = slide.create();
    const Options options{60, 100, 120, false};
    HRESULT hr = next ? next->Open(window, slide.path, options) : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) hr = next->SetPlaying(true);
    // Activation can send WM_MOUSEMOVE for a stationary pointer. Start with
    // resting fluid and inject only real mouse motion or a button press.
    GetCursorPos(&cursor);
    ScreenToClient(window, &cursor);
    player = next;
    if (FAILED(hr) || !SetTimer(window, advance, slide.duration, nullptr)) {
        result = 4;
        DestroyWindow(window);
    }
}

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM key, LPARAM data) {
    switch (msg) {
    case WM_KEYDOWN:
        if (key == VK_ESCAPE) {
            DestroyWindow(window);
            return 0;
        }
        if (key >= VK_NUMPAD1 && key <= VK_NUMPAD3) key = '1' + key - VK_NUMPAD1;
        for (unsigned i = 0; i < ARRAYSIZE(slides); ++i) {
            if (key == slides[i].key) {
                if (!(data & (1L << 30))) Start(window, i);
                return 0;
            }
        }
        break;
    case WM_TIMER:
        if (key == advance) Start(window, current + 1);
        else if (player) player->Message(msg, key, data);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        if (!player) break;
        const POINT p{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
        if (msg == WM_MOUSEMOVE) {
            if (!tracking) {
                TRACKMOUSEEVENT event{sizeof(event), TME_LEAVE, window, 0};
                tracking = TrackMouseEvent(&event) != FALSE;
            }
            if (p.x == cursor.x && p.y == cursor.y) return 0;
        }
        cursor = p;
        if (msg == WM_LBUTTONDOWN) SetCapture(window);
        player->Mouse(msg, key, p);
        if (msg == WM_LBUTTONUP && GetCapture() == window) ReleaseCapture();
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking = false;
        if (player && slides[current].create == CreateScene) player->Mouse(msg, key, cursor);
        return 0;
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<const RECT*>(data);
        SetWindowPos(window, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SIZE:
        if (player && key != SIZE_MINIMIZED) player->Resize();
        return 0;
    case WM_ERASEBKGND:
        if (player) return 1;
        break;
    case WM_RENDER_ERROR:
        result = 5;
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        Stop(window);
        PostQuitMessage(result);
        return 0;
    }
    return DefWindowProcW(window, msg, key, data);
}

int Run(HINSTANCE instance) {
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = WindowProc;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"WispWall.Showcase";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 3;
    RECT area{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return 3;
    const int width = area.right-area.left, height = area.bottom-area.top;
    const UINT dpi = GetDpiForSystem();
    int unit = MulDiv(100, dpi, 96);
    if (unit > width/20) unit = width/20;
    if (unit > height/12) unit = height/12;
    RECT bounds{0, 0, 16*unit, 9*unit};
    constexpr DWORD style = WS_CAPTION | WS_SYSMENU;
    if (!AdjustWindowRectExForDpi(&bounds, style, FALSE, 0, dpi)) return 3;
    const int w = bounds.right-bounds.left, h = bounds.bottom-bounds.top;
    HWND window = CreateWindowExW(0, wc.lpszClassName, slides[0].title, style,
        area.left+(width-w)/2, area.top+(height-h)/2, w, h, nullptr, nullptr, instance, nullptr);
    if (!window) return 3;
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    UpdateWindow(window);
    Start(window, 0);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    int code = Run(instance);
    CoUninitialize();
    return code;
}
