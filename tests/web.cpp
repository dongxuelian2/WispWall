// Hidden-window integration test. Check suspension directly in WebView2.
#include "../src/web.cpp"
#include <cstdio>

static bool Pump(HWND window, DWORD duration) {
    ULONGLONG stop = GetTickCount64() + duration;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.hwnd == window && msg.message == WM_RENDER_ERROR) {
                std::printf("WebView2 error 0x%08lx\n", DWORD(msg.wParam));
                return false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        ULONGLONG now = GetTickCount64();
        if (now >= stop) return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(stop - now), QS_ALLINPUT);
    }
}

static bool HasTitle(Session* session, const wchar_t* expected) {
    LPWSTR title = nullptr;
    bool matches = session->view && SUCCEEDED(session->view->get_DocumentTitle(&title)) &&
        title && !lstrcmpW(title, expected);
    CoTaskMemFree(title);
    return matches;
}

static int Run(HWND w) {
    constexpr auto path = L"tests/web page.html";
    Web rejected;
    if (SUCCEEDED(rejected.Open(w, L"https://example.invalid/index.html", {}))) return 1;
    Web active;
    HRESULT hr = active.Open(w, path, {});
    if (FAILED(hr)) { std::printf("Open: 0x%08lx\n", DWORD(hr)); return 2; }
    auto state = active.session;
    if (state->started || !state->Local(state->url) || state->Local(L"https://example.invalid/")) return 3;
    hr = active.SetPlaying(true);
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return 77;
    if (FAILED(hr)) { std::printf("Start: 0x%08lx\n", DWORD(hr)); return 4; }
    // Page script can update the title one message pump before the host
    // receives NavigationCompleted. Require both signals before sending input.
    for (int i = 0; i < 150 && (!state->loaded || !HasTitle(state, L"ready")); ++i)
        if (!Pump(w, 100)) return 5;
    if (!HasTitle(state, L"ready") || !state->loaded) return 6;
    active.Mouse(WM_MOUSEMOVE, 0, {32, 32});
    active.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, {32, 32});
    active.Mouse(WM_LBUTTONUP, 0, {32, 32});
    if (!Pump(w, 500) || !HasTitle(state, L"clicked")) return 7;
    if (FAILED(active.SetPlaying(false))) return 8;
    auto before = active.Stats();
    if (!Pump(w, 500)) return 9;
    BOOL suspended = FALSE;
    if (FAILED(state->view->get_IsSuspended(&suspended)) || !suspended ||
        !before.seconds || active.Stats().seconds != before.seconds) return 10;
    if (FAILED(active.SetPlaying(true)) || !Pump(w, 200) ||
        FAILED(state->view->get_IsSuspended(&suspended)) || suspended ||
        active.Stats().seconds <= before.seconds || !HasTitle(state, L"clicked")) return 11;
    {
        Web switching;
        if (FAILED(switching.Open(w, path, {})) || FAILED(switching.SetPlaying(true))) return 12;
    }
    return Pump(w, 200) ? 0 : 13;
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 14;
    HWND w = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_LAYERED, L"STATIC", L"", WS_POPUP,
                            0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    int result = w && SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA) ? Run(w) : 15;
    if (w) DestroyWindow(w);
    CoUninitialize();
    std::printf("WebView2 integration result %d\n", result);
    return result;
}
