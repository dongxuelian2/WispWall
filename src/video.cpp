#include "renderer.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <mferror.h>
#include <wrl/client.h>
#include <new>

namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT MediaEvent = WM_APP + 101;

// MF invokes notifications on worker threads. The callback never dereferences the player.
class Notify final : public IMFMediaEngineNotify {
    LONG refs = 1;
    HWND window;
public:
    explicit Notify(HWND hwnd) : window(hwnd) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != __uuidof(IMFMediaEngineNotify)) return E_NOINTERFACE;
        *out = static_cast<IMFMediaEngineNotify*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR arg, DWORD detail) override {
        switch (event) {
        case MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE:
            SetEvent(reinterpret_cast<HANDLE>(arg));
            break;
        case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
        case MF_MEDIA_ENGINE_EVENT_FORMATCHANGE:
        case MF_MEDIA_ENGINE_EVENT_ENDED:
        case MF_MEDIA_ENGINE_EVENT_ERROR:
        case MF_MEDIA_ENGINE_EVENT_RESOURCELOST:
            PostMessageW(window, MediaEvent, event, detail);
        }
        return S_OK;
    }
};

#define CHECK(call) do { HRESULT status_ = (call); if (FAILED(status_)) return status_; } while (0)

class Video final : public Renderer {
    ComPtr<IMFMediaEngineEx> engine;
    HMODULE platform = nullptr;
    decltype(&MFShutdown) shutdown = nullptr;
    HWND window = nullptr;
    bool playing = false;

    ULONGLONG Counter(MF_MEDIA_ENGINE_STATISTIC id) {
        PROPVARIANT value{};
        ULONGLONG n = 0;
        if (SUCCEEDED(engine->GetStatistics(id, &value))) {
            if (value.vt == VT_UI4) n = value.ulVal;
            if (value.vt == VT_UI8) n = value.uhVal.QuadPart;
            PropVariantClear(&value);
        }
        return n;
    }
    void DisableAudio() {
        DWORD streams = 0;
        bool changed = false;
        if (FAILED(engine->GetNumberOfStreams(&streams))) return;
        for (DWORD i = 0; i < streams; ++i) {
            PROPVARIANT type{};
            BOOL selected = FALSE;
            if (SUCCEEDED(engine->GetStreamSelection(i, &selected)) && selected &&
                SUCCEEDED(engine->GetStreamAttribute(i, MF_MT_MAJOR_TYPE, &type)) &&
                type.vt == VT_CLSID && *type.puuid == MFMediaType_Audio &&
                SUCCEEDED(engine->SetStreamSelection(i, FALSE))) changed = true;
            PropVariantClear(&type);
        }
        if (changed) engine->ApplyStreamSelections();
    }
public:
    HRESULT Open(HWND hwnd, const wchar_t* path, const Options&) override {
        window = hwnd;
        platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!platform) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
#define MF_FUNCTION(name) auto name##Fn = reinterpret_cast<decltype(&name)>(GetProcAddress(platform, #name))
        MF_FUNCTION(MFStartup);
        MF_FUNCTION(MFShutdown);
        MF_FUNCTION(MFCreateAttributes);
        MF_FUNCTION(MFCreateFile);
#undef MF_FUNCTION
        if (!MFStartupFn || !MFShutdownFn || !MFCreateAttributesFn || !MFCreateFileFn)
            return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        CHECK(MFStartupFn(MF_VERSION, MFSTARTUP_FULL));
        shutdown = MFShutdownFn;

        ComPtr<IMFMediaEngineClassFactory> factory;
        CHECK(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&factory)));
        ComPtr<IMFAttributes> attrs;
        CHECK(MFCreateAttributesFn(&attrs, 2));
        ComPtr<Notify> notify;
        notify.Attach(new(std::nothrow) Notify(hwnd));
        if (!notify) return E_OUTOFMEMORY;
        CHECK(attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get()));
        // Windowed mode lets MF schedule and present directly without a frame-copy loop.
        CHECK(attrs->SetUINT64(MF_MEDIA_ENGINE_PLAYBACK_HWND, reinterpret_cast<UINT_PTR>(hwnd)));
        ComPtr<IMFMediaEngine> base;
        CHECK(factory->CreateInstance(MF_MEDIA_ENGINE_FORCEMUTE, attrs.Get(), &base));
        CHECK(base.As(&engine));
        engine->EnableTimeUpdateTimer(FALSE);
        CHECK(engine->SetLoop(TRUE));
        ComPtr<IMFByteStream> stream;
        CHECK(MFCreateFileFn(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
                             MF_FILEFLAGS_NONE, path, &stream));
        BSTR url = SysAllocString(path);
        if (!url) return E_OUTOFMEMORY;
        HRESULT result = engine->SetSourceFromByteStream(stream.Get(), url);
        SysFreeString(url);
        return result;
    }
    void Message(UINT msg, WPARAM event, LPARAM data) override {
        if (msg != MediaEvent) return;
        HRESULT result = S_OK;
        switch (event) {
        case MF_MEDIA_ENGINE_EVENT_ERROR:
        case MF_MEDIA_ENGINE_EVENT_RESOURCELOST:
            result = FAILED((HRESULT)data) ? (HRESULT)data : MF_E_UNSUPPORTED_BYTESTREAM_TYPE;
            break;
        case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
            if (!engine->HasVideo()) { result = MF_E_INVALIDMEDIATYPE; break; }
            if (engine->HasAudio()) DisableAudio();
            [[fallthrough]];
        case MF_MEDIA_ENGINE_EVENT_FORMATCHANGE:
            Resize();
            break;
        case MF_MEDIA_ENGINE_EVENT_ENDED:
            if (playing) {
                result = engine->SetCurrentTime(0);
                if (SUCCEEDED(result)) result = engine->Play();
            }
            break;
        }
        if (FAILED(result)) PostMessageW(window, WM_RENDER_ERROR, result, 0);
    }
    void Resize() override {
        RECT r{};
        DWORD x = 0, y = 0;
        if (!engine || !GetClientRect(window, &r) || IsRectEmpty(&r) ||
            FAILED(engine->GetVideoAspectRatio(&x, &y)) || !x || !y) return;
        const double ratio = (double)x * r.bottom / ((double)y * r.right);
        const float dx = ratio > 1 ? (float)((1 - 1 / ratio) * .5) : 0;
        const float dy = ratio < 1 ? (float)((1 - ratio) * .5) : 0;
        MFVideoNormalizedRect crop{dx, dy, 1 - dx, 1 - dy};
        MFARGB black{0, 0, 0, 255};
        HRESULT hr = engine->UpdateVideoStream(&crop, &r, &black);
        if (FAILED(hr)) PostMessageW(window, WM_RENDER_ERROR, hr, 0);
    }
    HRESULT SetPlaying(bool active) override {
        if (active == playing) return S_OK;
        CHECK(active ? engine->Play() : engine->Pause());
        playing = active;
        return S_OK;
    }
    Statistics Stats() override {
        return {Counter(MF_MEDIA_ENGINE_STATISTIC_FRAMES_RENDERED),
                Counter(MF_MEDIA_ENGINE_STATISTIC_FRAMES_DROPPED), engine->GetCurrentTime()};
    }
    ~Video() override {
        if (engine) { engine->Shutdown(); engine.Reset(); }
        if (shutdown) shutdown();
        if (platform) FreeLibrary(platform);
    }
};
} // namespace

Renderer* CreateVideo() { return new(std::nothrow) Video; }
