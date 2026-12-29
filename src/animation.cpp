#include "renderer.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <cstring>
#include <new>
#ifdef WISPWALL_WEBP
#include <webp/demux.h>
#endif

namespace {
using Microsoft::WRL::ComPtr;

constexpr UINT MaxPixels = 4096 * 2304;
constexpr UINT MaxFrames = 30000;
constexpr UINT_PTR FrameTimer = 1;

bool ValidSize(UINT w, UINT h) {
    return w && h && w <= 16384 && h <= 16384 && w * h <= MaxPixels;
}

// Map compressed input once. Both decoders read it in place, and the OS can
// reclaim clean pages as needed. The view outlives the decoder and its stream.
struct FileView {
    BYTE* data = nullptr;
    DWORD size = 0;

    ~FileView() { if (data) UnmapViewOfFile(data); }
    HRESULT Open(const wchar_t* path) {
        HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        LARGE_INTEGER length;
        if (!GetFileSizeEx(file, &length) || length.QuadPart < 12 || length.QuadPart > 128 * 1024 * 1024) {
            CloseHandle(file);
            return WINCODEC_ERR_BADIMAGE;
        }
        size = static_cast<DWORD>(length.QuadPart);
        HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        CloseHandle(file);
        if (!mapping) return E_OUTOFMEMORY;
        data = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, size));
        CloseHandle(mapping);
        return data ? S_OK : E_OUTOFMEMORY;
    }
};

UINT ReadNumber(IWICMetadataQueryReader* metadata, const wchar_t* key) {
    PROPVARIANT v{};
    UINT value = 0;
    if (SUCCEEDED(metadata->GetMetadataByName(key, &v))) {
        if (v.vt == VT_UI2) value = v.uiVal;
        if (v.vt == VT_UI1) value = v.bVal;
        if (v.vt == VT_BOOL) value = v.boolVal != VARIANT_FALSE;
    }
    PropVariantClear(&v);
    return value;
}

struct Gif {
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICPalette> palette;
    DWORD* canvas = nullptr;
    DWORD* restore = nullptr;
    BYTE* indices = nullptr;
    UINT width = 0, height = 0;
    UINT disposal = 0;
    WICRect previous{};
    DWORD background = 0;

    ~Gif() {
        delete[] canvas;
        delete[] restore;
        delete[] indices;
    }

    HRESULT Open(const FileView& file, UINT& frames) {
        ComPtr<IWICImagingFactory> factory;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(hr)) return hr;
        ComPtr<IWICStream> stream;
        if (FAILED(hr = factory->CreateStream(&stream)) ||
            FAILED(hr = stream->InitializeFromMemory(file.data, file.size)) ||
            FAILED(hr = factory->CreatePalette(&palette)) ||
            FAILED(hr = CoCreateInstance(CLSID_WICGifDecoder, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(decoder.GetAddressOf()))) ||
            FAILED(hr = decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand)) ||
            FAILED(hr = decoder->GetFrameCount(&frames))) return hr;

        ComPtr<IWICMetadataQueryReader> meta;
        if (FAILED(hr = decoder->GetMetadataQueryReader(&meta))) return hr;
        width = ReadNumber(meta.Get(), L"/logscrdesc/Width");
        height = ReadNumber(meta.Get(), L"/logscrdesc/Height");
        if (!ValidSize(width, height) || !frames || frames > MaxFrames) return WINCODEC_ERR_BADIMAGE;
        if (SUCCEEDED(decoder->CopyPalette(palette.Get()))) {
            WICColor colors[256];
            UINT count;
            const UINT index = ReadNumber(meta.Get(), L"/logscrdesc/BackgroundColorIndex");
            if (SUCCEEDED(palette->GetColors(256, colors, &count)) && index < count)
                background = colors[index];
        }
        return S_OK;
    }

    // Disposal 2 clears the previous rectangle, 3 restores its old contents.
    // Only images that use disposal 3 need an extra canvas.
    void Dispose() {
        if (disposal != 2 && disposal != 3) return;
        for (int row = 0; row < previous.Height; ++row) {
            DWORD* dest = canvas + (previous.Y + row) * width + previous.X;
            if (disposal == 3)
                std::memcpy(dest, restore + row * previous.Width, previous.Width * sizeof(DWORD));
            else
                for (int x = 0; x < previous.Width; ++x) dest[x] = background;
        }
    }

    HRESULT Decode(UINT index, UINT& delay, RECT& dirty) {
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICMetadataQueryReader> meta;
        UINT w, h;
        HRESULT hr;
        if (FAILED(hr = decoder->GetFrame(index, &frame)) ||
            FAILED(hr = frame->GetSize(&w, &h)) ||
            FAILED(hr = frame->GetMetadataQueryReader(&meta))) return hr;
        const UINT x = ReadNumber(meta.Get(), L"/imgdesc/Left");
        const UINT y = ReadNumber(meta.Get(), L"/imgdesc/Top");
        if (!w || !h || x >= width || y >= height || w > width - x || h > height - y)
            return WINCODEC_ERR_BADIMAGE;
        if (!canvas) {
            canvas = new (std::nothrow) DWORD[width * height];
            indices = new (std::nothrow) BYTE[width * height];
            if (!canvas || !indices) return E_OUTOFMEMORY;
        }
        const UINT transparent = ReadNumber(meta.Get(), L"/grctlext/TransparencyFlag")
            ? ReadNumber(meta.Get(), L"/grctlext/TransparentColorIndex") : 256;
        delay = ReadNumber(meta.Get(), L"/grctlext/Delay") * 10;
        WICColor colors[256];
        UINT count;
        if (FAILED(hr = frame->CopyPalette(palette.Get())) ||
            FAILED(hr = palette->GetColors(256, colors, &count)) ||
            FAILED(hr = frame->CopyPixels(nullptr, w, w * h, indices))) return hr;

        dirty = {LONG(x), LONG(y), LONG(x + w), LONG(y + h)};
        if (!index) {
            if (transparent < 256) background = 0;
            if (w != width || h != height || transparent < 256 || ReadNumber(meta.Get(), L"/grctlext/Disposal") == 3)
                for (UINT p = 0; p < width * height; ++p) canvas[p] = background;
            dirty = {0, 0, LONG(width), LONG(height)};
        } else if (disposal == 2 || disposal == 3) {
            const RECT cleared{previous.X, previous.Y, previous.X + previous.Width,
                               previous.Y + previous.Height};
            UnionRect(&dirty, &dirty, &cleared);
            Dispose();
        }
        disposal = ReadNumber(meta.Get(), L"/grctlext/Disposal");
        previous = {int(x), int(y), int(w), int(h)};
        if (disposal == 3 && !restore) {
            restore = new (std::nothrow) DWORD[width * height];
            if (!restore) return E_OUTOFMEMORY;
        }
        for (UINT row = 0; row < h; ++row) {
            DWORD* dest = canvas + (y + row) * width + x;
            if (disposal == 3) std::memcpy(restore + row * w, dest, w * sizeof(DWORD));
            const BYTE* source = indices + row * w;
            for (UINT col = 0; col < w; ++col) {
                if (source[col] == transparent) continue;
                if (source[col] >= count) return WINCODEC_ERR_BADIMAGE;
                dest[col] = colors[source[col]];
            }
        }
        return S_OK;
    }
};

class Animation final : public Renderer {
    FileView file;
    Gif gif;
#ifdef WISPWALL_WEBP
    WebPAnimDecoder* webp = nullptr;
    int timestamp = 0;
#endif
    HWND window = nullptr;
    BITMAPINFO bitmap{};
    BYTE* pixels = nullptr;
    UINT frames = 0;
    UINT next = 0;
    RECT crop{};
    RECT client{};
    bool playing = false;
    UINT remaining = 0;
    ULONGLONG due = 0, started = 0, elapsed = 0, decoded = 0;

    HRESULT Advance() {
        UINT delay = 0;
        RECT dirty;
        if (gif.decoder) {
            HRESULT hr = gif.Decode(next, delay, dirty);
            if (FAILED(hr)) return hr;
            pixels = reinterpret_cast<BYTE*>(gif.canvas);
        }
#ifdef WISPWALL_WEBP
        else {
            if (!next) {
                WebPAnimDecoderReset(webp);
                timestamp = 0;
            }
            // libwebp adds the next 24-bit frame duration to a signed int.
            const int last = timestamp;
            if (last > INT_MAX - 0xffffff || !WebPAnimDecoderGetNext(webp, &pixels, &timestamp))
                return WINCODEC_ERR_BADIMAGE;
            delay = static_cast<UINT>(timestamp - last);
            dirty = crop;
        }
#endif
        ++decoded;
        if (++next == frames) next = 0;
        remaining = delay ? (delay < 10 ? 10 : delay) : 100;
        RECT visible;
        if (IntersectRect(&visible, &dirty, &crop)) {
            const LONG w = crop.right - crop.left, h = crop.bottom - crop.top;
            RECT update{MulDiv(visible.left - crop.left, client.right, w) - 1,
                        MulDiv(visible.top - crop.top, client.bottom, h) - 1,
                        MulDiv(visible.right - crop.left, client.right, w) + 1,
                        MulDiv(visible.bottom - crop.top, client.bottom, h) + 1};
            InvalidateRect(window, &update, FALSE);
        }
        return S_OK;
    }

    HRESULT Schedule() {
        if (frames == 1) return S_OK;
        const ULONGLONG now = GetTickCount64();
        due += remaining;
        if (due <= now) due = now + USER_TIMER_MINIMUM;
        return SetTimer(window, FrameTimer, static_cast<UINT>(due - now), nullptr) ? S_OK : E_FAIL;
    }

public:
    ~Animation() override {
        if (playing && frames > 1) KillTimer(window, FrameTimer);
#ifdef WISPWALL_WEBP
        WebPAnimDecoderDelete(webp);
#endif
    }

    HRESULT Open(HWND target, const wchar_t* path, const Options&) override {
        window = target;
        HRESULT hr = file.Open(path);
        if (FAILED(hr)) return hr;
        auto& b = bitmap.bmiHeader;
        b.biSize = sizeof(b);
        b.biPlanes = 1;
        b.biBitCount = 32;
        if (std::memcmp(file.data, "GIF8", 4) == 0) {
            if (FAILED(hr = gif.Open(file, frames))) return hr;
            b.biWidth = LONG(gif.width);
            b.biHeight = -LONG(gif.height);
        }
#ifdef WISPWALL_WEBP
        else if (!std::memcmp(file.data, "RIFF", 4) && !std::memcmp(file.data + 8, "WEBP", 4)) {
            WebPBitstreamFeatures features;
            if (WebPGetFeatures(file.data, file.size, &features) != VP8_STATUS_OK ||
                !ValidSize(features.width, features.height)) return WINCODEC_ERR_BADIMAGE;
            WebPAnimDecoderOptions options;
            if (!WebPAnimDecoderOptionsInit(&options)) return E_FAIL;
            options.color_mode = MODE_bgrA;
            const WebPData data{file.data, file.size};
            webp = WebPAnimDecoderNew(&data, &options);
            WebPAnimInfo info;
            if (!webp || !WebPAnimDecoderGetInfo(webp, &info) ||
                !info.frame_count || info.frame_count > MaxFrames) return WINCODEC_ERR_BADIMAGE;
            b.biWidth = LONG(info.canvas_width);
            b.biHeight = -LONG(info.canvas_height);
            frames = info.frame_count;
        }
#endif
        else return WINCODEC_ERR_UNKNOWNIMAGEFORMAT;
        Resize();
        return S_OK;
    }

    HRESULT SetPlaying(bool play) override {
        if (play == playing) return S_OK;
        if (!play) {
            if (frames > 1) KillTimer(window, FrameTimer);
            const ULONGLONG now = GetTickCount64();
            elapsed += now - started;
            remaining = due > now ? static_cast<UINT>(due - now) : USER_TIMER_MINIMUM;
            playing = false;
            return S_OK;
        }
        started = due = GetTickCount64();
        if (!pixels) {
            const HRESULT hr = Advance();
            if (FAILED(hr)) return hr;
        } else InvalidateRect(window, nullptr, FALSE);
        const HRESULT hr = Schedule();
        playing = SUCCEEDED(hr);
        return hr;
    }

    void Message(UINT msg, WPARAM id, LPARAM) override {
        if (msg != WM_TIMER || id != FrameTimer || !playing || frames == 1 || GetTickCount64() < due)
            return;
        HRESULT hr = Advance();
        if (SUCCEEDED(hr)) hr = Schedule();
        if (FAILED(hr)) {
            SetPlaying(false);
            PostMessageW(window, WM_RENDER_ERROR, static_cast<WPARAM>(hr), 0);
        }
    }

    void Resize() override {
        if (!GetClientRect(window, &client) || IsRectEmpty(&client)) return;
        const LONG w = bitmap.bmiHeader.biWidth, h = -bitmap.bmiHeader.biHeight;
        LONG cw = w, ch = h;
        if (LONGLONG(w) * client.bottom > LONGLONG(h) * client.right)
            cw = MulDiv(h, client.right, client.bottom);
        else
            ch = MulDiv(w, client.bottom, client.right);
        if (cw < 1) cw = 1;
        if (ch < 1) ch = 1;
        crop = {(w - cw) / 2, (h - ch) / 2, (w - cw) / 2 + cw, (h - ch) / 2 + ch};
        if (playing) InvalidateRect(window, nullptr, FALSE);
    }

    void Paint(HDC dc) override {
        if (!playing || !pixels || IsRectEmpty(&client)) return;
        StretchDIBits(dc, 0, 0, client.right, client.bottom,
                      crop.left, crop.top, crop.right - crop.left, crop.bottom - crop.top,
                      pixels, &bitmap, DIB_RGB_COLORS, SRCCOPY);
    }

    Statistics Stats() override {
        const ULONGLONG ms = elapsed + (playing ? GetTickCount64() - started : 0);
        return {decoded, 0, ms / 1000.0};
    }
};
} // namespace

Renderer* CreateAnimation() { return new (std::nothrow) Animation(); }
