#include "../src/renderer.h"

#include <objbase.h>
#include <cstdio>

namespace {
// Three lossless 4x4 frames: red, blue top-left, green bottom-right with
// the top-left restored to red. The GIF uses restore-to-previous disposal.
constexpr char Gif[] =
    "47494638396104000400810000ff000000000000000000000021ff0b4e45545343415045322e300301000000"
    "21f90404040000002c00000000040004000008090001081c48b020808000"
    "21f9040d090002002c000000000100010081ff00000000ff00000000000008040003040400"
    "21f90405050002002c00000000040004008100ff00ff0000000000000000080b0003081848b06041000101003b";
#ifdef WISPWALL_WEBP
constexpr char Webp[] =
    "52494646c000000057454250565038580a00000012000000030000030000414e494d06000000000000000000"
    "414e4d4628000000000000000000030000030000280000025650384c0f0000002f03c000000710fd8ffe0722a2ff0100"
    "414e4d46280000000000000000000000000000005a0000005650384c0f0000002f000000000710d1fffe0722a2ff0100"
    "414e4d4634000000000000000000030000030000320000005650384c1c0000002f03c0001017201048da1f7a8df98ff90f6c41209be22fb222fa1f31";
#endif

struct Fixture {
    wchar_t path[MAX_PATH]{};
    HWND window = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    Renderer* renderer = nullptr;

    HRESULT Open(const char* hex) {
        wchar_t folder[MAX_PATH];
        if (!GetTempPathW(MAX_PATH, folder) || !GetTempFileNameW(folder, L"wwa", 0, path)) return E_FAIL;
        FILE* output = _wfopen(path, L"wb");
        if (!output) return E_FAIL;
        for (; *hex; hex += 2) {
            unsigned b;
            std::sscanf(hex, "%2x", &b);
            std::fputc(static_cast<int>(b), output);
        }
        std::fclose(output);
        // Message-only window and memory DC keep the real desktop untouched.
        window = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 4, 4, HWND_MESSAGE, nullptr, nullptr, nullptr);
        dc = CreateCompatibleDC(nullptr);
        bitmap = CreateBitmap(4, 4, 1, 32, nullptr);
        renderer = CreateAnimation();
        if (!window || !dc || !bitmap || !renderer || !SelectObject(dc, bitmap)) return E_FAIL;
        return renderer->Open(window, path, {});
    }

    bool Tick() const {
        const ULONGLONG before = renderer->Stats().frames;
        const ULONGLONG start = GetTickCount64();
        while (GetTickCount64() - start < 1500) {
            MSG msg;
            if (PeekMessageW(&msg, window, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_RENDER_ERROR) return false;
                renderer->Message(msg.message, msg.wParam, msg.lParam);
                if (renderer->Stats().frames == before + 1) return true;
            } else Sleep(1);
        }
        return false;
    }

    bool Pixels(COLORREF first, COLORREF last) const {
        renderer->Paint(dc);
        return GetPixel(dc, 0, 0) == first && GetPixel(dc, 3, 3) == last;
    }

    ~Fixture() {
        delete renderer;
        if (window) DestroyWindow(window);
        if (dc) DeleteDC(dc);
        if (bitmap) DeleteObject(bitmap);
        if (path[0]) DeleteFileW(path);
    }
};

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "animation.cpp:%d failed: %s\n", __LINE__, #test); \
    return false; \
} } while (false)

bool Playback(const char* hex) {
    Fixture f;
    CHECK(SUCCEEDED(f.Open(hex)));
    CHECK(f.renderer->Stats().frames == 0);
    CHECK(SUCCEEDED(f.renderer->SetPlaying(true)));
    const COLORREF red = RGB(255, 0, 0);
    CHECK(f.Pixels(red, red));
    CHECK(SUCCEEDED(f.renderer->SetPlaying(false)));
    Sleep(120);
    f.renderer->Message(WM_TIMER, 1, 0);
    CHECK(f.renderer->Stats().frames == 1);
    CHECK(SUCCEEDED(f.renderer->SetPlaying(true)));
    CHECK(f.Pixels(red, red));
    CHECK(f.Tick() && f.Pixels(RGB(0, 0, 255), red));
    CHECK(f.Tick() && f.Pixels(red, RGB(0, 255, 0)));
    CHECK(f.Tick() && f.Pixels(red, red));
    return true;
}

bool Run() {
    CHECK(Playback(Gif));
#ifdef WISPWALL_WEBP
    CHECK(Playback(Webp));
#endif
    Fixture invalid;
    CHECK(FAILED(invalid.Open("474946383961ffffffff000000")));
    return true;
}
} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const bool ok = Run();
    CoUninitialize();
    if (ok) std::puts("Animation checks passed");
    return ok ? 0 : 1;
}
