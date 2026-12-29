#include "renderer.h"

#ifndef WISPWALL_WEB
Renderer* CreateWeb() { return nullptr; }
#else
#include <WebView2.h>
#include <dcomp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <wrl/client.h>
#include <new>

namespace {

using Microsoft::WRL::ComPtr;
#define WEB_TRY(call) do { HRESULT result_ = (call); if (FAILED(result_)) return result_; } while (0)

using CreateEnvironment = decltype(&CreateCoreWebView2EnvironmentWithOptions);

CreateEnvironment Loader() {
#ifdef _MSC_VER
    return CreateCoreWebView2EnvironmentWithOptions;
#else
    // Keep the loader mapped for pending asynchronous completions. Never
    // search PATH, the working directory, or the wallpaper's own directory.
    static CreateEnvironment create;
    if (!create) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!n || n >= MAX_PATH || !PathRemoveFileSpecW(path) ||
            !PathAppendW(path, L"WebView2Loader.dll")) return nullptr;
        HMODULE dll = LoadLibraryExW(path, nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (dll) create = reinterpret_cast<CreateEnvironment>(
            GetProcAddress(dll, "CreateCoreWebView2EnvironmentWithOptions"));
        if (dll && !create) FreeLibrary(dll);
    }
    return create;
#endif
}

// WebView2 retains its callbacks asynchronously. Session outlives the host
// renderer when a wallpaper is switched while the browser is starting.
struct Session final :
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
    ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler,
    ICoreWebView2TrySuspendCompletedHandler,
    ICoreWebView2NavigationStartingEventHandler,
    ICoreWebView2NavigationCompletedEventHandler,
    ICoreWebView2PermissionRequestedEventHandler,
    ICoreWebView2NewWindowRequestedEventHandler,
    ICoreWebView2DownloadStartingEventHandler,
    ICoreWebView2LaunchingExternalUriSchemeEventHandler,
    ICoreWebView2WebResourceRequestedEventHandler {
    LONG refs = 1;
    HWND window = nullptr;
    bool started = false, playing = false, navigated = false, pending = false, loaded = false;
    ULONGLONG elapsed = 0, since = 0;
    wchar_t directory[MAX_PATH]{}, hostname[64]{}, origin[80]{}, url[3072]{};
    ComPtr<ICoreWebView2Environment10> environment;
    ComPtr<ICoreWebView2CompositionController> input;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2_22> view;
    ComPtr<IDCompositionDesktopDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> visual;

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = InterlockedDecrement(&refs);
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown)
            *out = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
#define MATCH(type) else if (iid == IID_##type) *out = static_cast<type*>(this)
        MATCH(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler);
        MATCH(ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler);
        MATCH(ICoreWebView2TrySuspendCompletedHandler);
        MATCH(ICoreWebView2NavigationStartingEventHandler);
        MATCH(ICoreWebView2NavigationCompletedEventHandler);
        MATCH(ICoreWebView2PermissionRequestedEventHandler);
        MATCH(ICoreWebView2NewWindowRequestedEventHandler);
        MATCH(ICoreWebView2DownloadStartingEventHandler);
        MATCH(ICoreWebView2LaunchingExternalUriSchemeEventHandler);
        MATCH(ICoreWebView2WebResourceRequestedEventHandler);
#undef MATCH
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    HRESULT Prepare(HWND host, const wchar_t* path) {
        if (!host || !path) return E_INVALIDARG;
        wchar_t* file = nullptr;
        DWORD n = GetFullPathNameW(path, MAX_PATH, directory, &file);
        if (!n || n >= MAX_PATH || !file || directory[1] != L':' ||
            wcschr(directory + 2, L':')) return E_INVALIDARG;
        wchar_t drive[] = {directory[0], L':', L'\\', 0};
        if (GetDriveTypeW(drive) == DRIVE_REMOTE) return E_INVALIDARG;
        auto ext = PathFindExtensionW(file);
        if (lstrcmpiW(ext, L".html") && lstrcmpiW(ext, L".htm")) return E_INVALIDARG;
        DWORD attr = GetFileAttributesW(directory);
        if (attr == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
        if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return E_INVALIDARG;

        // An isolated HTTPS origin per wallpaper supports ES modules, Canvas
        // and WebGL without file:// access or a listening local HTTP server.
        GUID guid{};
        wchar_t id[40];
        WEB_TRY(CoCreateGuid(&guid));
        if (!StringFromGUID2(guid, id, ARRAYSIZE(id))) return E_FAIL;
        id[37] = 0;
        WEB_TRY(StringCchPrintfW(hostname, ARRAYSIZE(hostname), L"%ls.invalid", id + 1));
        WEB_TRY(StringCchPrintfW(origin, ARRAYSIZE(origin), L"https://%ls/", hostname));
        WEB_TRY(StringCchCopyW(url, ARRAYSIZE(url), origin));
        DWORD pos = lstrlenW(origin), capacity = ARRAYSIZE(url) - pos;
        WEB_TRY(UrlEscapeW(file, url + pos, &capacity,
                           URL_ESCAPE_AS_UTF8 | URL_ESCAPE_SEGMENT_ONLY | URL_ESCAPE_PERCENT));
        if (!PathRemoveFileSpecW(directory)) return E_INVALIDARG;
        window = host;
        return S_OK;
    }

    HRESULT Start() {
        auto create = Loader();
        if (!create) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
        wchar_t data[MAX_PATH];
        WEB_TRY(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, data));
        if (!PathAppendW(data, L"WispWall\\WebView2")) return E_FAIL;
        WEB_TRY(create(nullptr, data, nullptr, this));
        started = true;
        return S_OK;
    }

    void Close() {
        window = nullptr;
        if (controller) controller->Close(); // Unregisters all event handlers.
        view.Reset();
        input.Reset();
        controller.Reset();
        visual.Reset();
        target.Reset();
        device.Reset();
        environment.Reset();
    }

    HRESULT Report(HRESULT hr) {
        if (window && FAILED(hr)) PostMessageW(window, WM_RENDER_ERROR, static_cast<WPARAM>(hr), 0);
        return S_OK;
    }

    HRESULT Connect(ICoreWebView2Environment* env) {
        WEB_TRY(env->QueryInterface(IID_ICoreWebView2Environment10, &environment));
        ComPtr<ICoreWebView2ControllerOptions> options;
        WEB_TRY(environment->CreateCoreWebView2ControllerOptions(&options));
        WEB_TRY(options->put_IsInPrivateModeEnabled(TRUE));
        return environment->CreateCoreWebView2CompositionControllerWithOptions(window, options.Get(), this);
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (!window) return S_OK;
        return Report(FAILED(hr) ? hr : env ? Connect(env) : E_FAIL);
    }

    HRESULT Mount(ICoreWebView2CompositionController* composition) {
        input = composition;
        WEB_TRY(input->QueryInterface(IID_ICoreWebView2Controller, &controller));
        WEB_TRY(controller->put_IsVisible(FALSE));
        ComPtr<ICoreWebView2> base;
        WEB_TRY(controller->get_CoreWebView2(&base));
        WEB_TRY(base->QueryInterface(IID_ICoreWebView2_22, &view));
        ComPtr<ICoreWebView2Settings> settings;
        WEB_TRY(view->get_Settings(&settings));
        WEB_TRY(settings->put_AreHostObjectsAllowed(FALSE));
        WEB_TRY(settings->put_IsWebMessageEnabled(FALSE));
        WEB_TRY(settings->put_AreDefaultContextMenusEnabled(FALSE));
        WEB_TRY(settings->put_AreDefaultScriptDialogsEnabled(FALSE));
        WEB_TRY(settings->put_AreDevToolsEnabled(FALSE));
        WEB_TRY(settings->put_IsStatusBarEnabled(FALSE));
        WEB_TRY(settings->put_IsBuiltInErrorPageEnabled(FALSE));
        WEB_TRY(view->put_IsMuted(TRUE));
        EventRegistrationToken token{};
        WEB_TRY(view->add_NavigationStarting(this, &token));
        WEB_TRY(view->add_FrameNavigationStarting(this, &token));
        WEB_TRY(view->add_NavigationCompleted(this, &token));
        WEB_TRY(view->add_PermissionRequested(this, &token));
        WEB_TRY(view->add_NewWindowRequested(this, &token));
        WEB_TRY(view->add_DownloadStarting(this, &token));
        WEB_TRY(view->add_LaunchingExternalUriScheme(this, &token));
        WEB_TRY(view->add_WebResourceRequested(this, &token));
        WEB_TRY(view->AddWebResourceRequestedFilterWithRequestSourceKinds(
            L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL));
        WEB_TRY(view->SetVirtualHostNameToFolderMapping(
            hostname, directory, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY));

        // Visual hosting lets Explorer own the desktop input. No bitmap
        // readback, synthetic desktop clicks or additional rendering thread.
        // Mount only runs on the controller STA.
        static HMODULE dcomp;
        if (!dcomp) dcomp = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto create = dcomp ? reinterpret_cast<decltype(&DCompositionCreateDevice2)>(
            GetProcAddress(dcomp, "DCompositionCreateDevice2")) : nullptr;
        if (!create) return E_NOINTERFACE;
        WEB_TRY(create(nullptr, IID_PPV_ARGS(&device)));
        WEB_TRY(device->CreateTargetForHwnd(window, TRUE, &target));
        WEB_TRY(device->CreateVisual(&visual));
        WEB_TRY(target->SetRoot(visual.Get()));
        WEB_TRY(input->put_RootVisualTarget(visual.Get()));
        WEB_TRY(device->Commit());
        WEB_TRY(Resize());
        return ApplyPlayback();
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2CompositionController* composition) override {
        if (!window) {
            ComPtr<ICoreWebView2Controller> late;
            if (composition && SUCCEEDED(composition->QueryInterface(IID_ICoreWebView2Controller, &late)))
                late->Close();
            return S_OK;
        }
        return Report(FAILED(hr) ? hr : composition ? Mount(composition) : E_FAIL);
    }

    HRESULT Resize() {
        if (!controller) return S_OK;
        RECT bounds{};
        if (!GetClientRect(window, &bounds)) return E_HANDLE;
        WEB_TRY(controller->put_Bounds(bounds));
        return controller->NotifyParentWindowPositionChanged();
    }

    HRESULT ApplyPlayback() {
        if (!started) return playing ? Start() : S_OK;
        if (!view) return S_OK;
        if (playing) {
            WEB_TRY(view->Resume());
            WEB_TRY(controller->put_IsVisible(TRUE));
            if (!navigated) {
                WEB_TRY(view->Navigate(url));
                navigated = true;
            }
            return S_OK;
        }
        WEB_TRY(controller->put_IsVisible(FALSE));
        if (!pending) {
            WEB_TRY(view->TrySuspend(this));
            pending = true;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL suspended) override {
        pending = false;
        if (!window) return S_OK;
        if (playing) return Report(view->Resume()); // Show raced a pending suspend.
        return Report(FAILED(hr) ? hr : suspended ? S_OK : E_FAIL);
    }

    bool Local(const wchar_t* uri) const {
        return uri && !_wcsnicmp(uri, origin, lstrlenW(origin));
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* arg) override {
        LPWSTR uri = nullptr;
        bool allow = SUCCEEDED(arg->get_Uri(&uri)) && uri && !lstrcmpiW(url, uri);
        CoTaskMemFree(uri);
        return allow ? S_OK : arg->put_Cancel(TRUE);
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* arg) override {
        BOOL ok = FALSE;
        COREWEBVIEW2_WEB_ERROR_STATUS status{};
        if (SUCCEEDED(arg->get_IsSuccess(&ok)) && ok) {
            if (!loaded) {
                loaded = true;
                if (playing) since = GetTickCount64();
            }
            return S_OK;
        }
        if (SUCCEEDED(arg->get_WebErrorStatus(&status)) &&
            status == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) return S_OK;
        return Report(E_FAIL);
    }

    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* arg) override {
        return arg->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* arg) override {
        return arg->put_Handled(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* arg) override {
        return arg->put_Cancel(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* arg) override {
        return arg->put_Cancel(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* arg) override {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        LPWSTR uri = nullptr;
        bool allow = SUCCEEDED(arg->get_Request(&request)) && SUCCEEDED(request->get_Uri(&uri)) &&
            uri && (Local(uri) || !_wcsnicmp(uri, L"data:", 5) ||
                    (!_wcsnicmp(uri, L"blob:", 5) && Local(uri + 5)));
        CoTaskMemFree(uri);
        if (allow || !environment) return S_OK;
        ComPtr<ICoreWebView2WebResourceResponse> denied;
        WEB_TRY(environment->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &denied));
        return arg->put_Response(denied.Get());
    }
};

struct Web final : Renderer {
    Session* session = nullptr;
    ~Web() override {
        if (session) {
            session->Close();
            session->Release();
        }
    }
    HRESULT Open(HWND window, const wchar_t* path, const Options&) override {
        session = new(std::nothrow) Session;
        return session ? session->Prepare(window, path) : E_OUTOFMEMORY;
    }
    HRESULT SetPlaying(bool playing) override {
        if (session->playing == playing) return S_OK;
        if (session->loaded) {
            if (playing) session->since = GetTickCount64();
            else session->elapsed += GetTickCount64() - session->since;
        }
        session->playing = playing;
        return session->ApplyPlayback();
    }
    Statistics Stats() override {
        if (!session || !session->loaded) return {};
        ULONGLONG ms = session->elapsed;
        if (session->playing) ms += GetTickCount64() - session->since;
        return {0, 0, static_cast<double>(ms) / 1000};
    }
    void Resize() override {
        if (session) session->Report(session->Resize());
    }
    void Mouse(UINT msg, WPARAM keys, POINT pt) override {
        if (!session->playing || !session->input) return;
        UINT data = 0;
        if (msg == WM_MOUSELEAVE) { keys = 0; pt = {}; }
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL)
            data = static_cast<UINT>(GET_WHEEL_DELTA_WPARAM(keys));
        session->input->SendMouseInput(static_cast<COREWEBVIEW2_MOUSE_EVENT_KIND>(msg),
            static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(LOWORD(keys)), data, pt);
    }
};

#undef WEB_TRY
} // namespace

Renderer* CreateWeb() { return new(std::nothrow) Web; }
#endif
