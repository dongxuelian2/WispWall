#include "ui.h"
namespace {
HWND browser;
void Position(RECT bounds) {
    if (browser) SetWindowPos(browser,nullptr,bounds.left,bounds.top,
        bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOZORDER|SWP_NOACTIVATE);
}
} // namespace

HWND OnlineWindow() { return browser; }
void CloseOnline() { if (browser) DestroyWindow(browser); browser=nullptr; }

#ifndef WISPWALL_WEB
bool OnlineDownloading() { return false; }
void RememberSpace(const wchar_t*) {}
void LayoutOnline(RECT bounds) { Position(bounds); }
void HideOnline() { if (browser) ShowWindow(browser,SW_HIDE); }
void SearchOnline(const wchar_t*) {}
void ShowOnline(HWND owner,RECT bounds) {
    if (!browser) browser=CreateWindowExW(0,L"Static",L"当前版本未启用 WebView2。",
        WS_CHILD|SS_CENTER|SS_CENTERIMAGE,0,0,0,0,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    LayoutOnline(bounds);
    if (browser) ShowWindow(browser,SW_SHOWNA);
}
#else
#include "online_fetch.h"
#include "web_loader.h"
#include <wrl/client.h>
#include <strsafe.h>
#include <shlobj.h>
#include <new>

namespace {
using Microsoft::WRL::ComPtr;
using online::Job;
constexpr UINT failure=WM_APP+83, changeTab=WM_APP+84;
constexpr WPARAM libraryAction=3, spaceAction=4;
constexpr UINT_PTR idleTimer=1;
constexpr UINT idleMs=30000;
// In-memory page model only. WebView2 and all decoded previews are discarded
// after an idle tab switch. The snapshot dies with the owning dialog.
wchar_t* snapshot;
// Keep explicit video visits only for this library session. No browsing
// history or copied site index on disk. The bridge accepts media URLs only.
wchar_t visited[8192]{};
void SendVisits(ICoreWebView2* view) {
    if (*visited) view->PostWebMessageAsString(visited);
}
constexpr wchar_t catalogClass[]=L"WispWall.Discover";
#define TRY_VIEW(x) do { HRESULT hr_=(x); if (FAILED(hr_)) return hr_; } while (0)

// The trusted page is embedded in the application. No HTTP server or
// third-party JavaScript is needed for browsing.
HRESULT Navigate(ICoreWebView2* view) {
    HMODULE app=GetModuleHandleW(nullptr);
    HRSRC src[5];
    DWORD size=0;
    for (unsigned i=0;i<ARRAYSIZE(src);++i) {
        src[i]=FindResourceW(app,MAKEINTRESOURCEW(180+i),RT_RCDATA);
        if (!src[i]) return E_FAIL;
        size+=SizeofResource(app,src[i]);
    }
    auto page=new(std::nothrow) wchar_t[size+128];
    if (!page) return E_OUTOFMEMORY;
    int pos=0;
    for (auto r:src) {
        const char* bytes=static_cast<const char*>(LockResource(LoadResource(app,r)));
        int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,SizeofResource(app,r),page+pos,size+100-pos);
        if (!count) { delete[] page; return E_FAIL; }
        pos+=count;
        page[pos++]=L'\n';
    }
    StringCchCopyW(page+pos,size+128-pos,L"</script></body></html>");
    HRESULT hr=view->NavigateToString(page);
    delete[] page;
    return hr;
}

void Stop(Job*& job) {
    if (job) { job->Cancel(); job->Release(); job=nullptr; }
}

struct Catalog final :
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
    ICoreWebView2WebMessageReceivedEventHandler,
    ICoreWebView2NavigationStartingEventHandler,
    ICoreWebView2NewWindowRequestedEventHandler,
    ICoreWebView2AcceleratorKeyPressedEventHandler,
    ICoreWebView2DownloadStartingEventHandler {
    LONG refs=1;
    HWND window=nullptr;
    bool navigating=false;
    bool ready=false;
    RECT viewport{};
    POINT screenOrigin{LONG_MIN,LONG_MIN};
    int visible=-1;
    wchar_t search[88]{};
    ComPtr<ICoreWebView2Environment10> env;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2_8> view;
    // The catalog queues lists three at a time, leaving one slot available
    // for a wallpaper detail page. Downloads have a separate lifetime.
    Job* pages[4]{};
    Job* file=nullptr;

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n=InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid==IID_IUnknown) *out=static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
#define AS(type) else if (iid==IID_##type) *out=static_cast<type*>(this)
        AS(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler);
        AS(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler);
        AS(ICoreWebView2WebMessageReceivedEventHandler);
        AS(ICoreWebView2NavigationStartingEventHandler);
        AS(ICoreWebView2NewWindowRequestedEventHandler);
        AS(ICoreWebView2AcceleratorKeyPressedEventHandler);
        AS(ICoreWebView2DownloadStartingEventHandler);
#undef AS
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    bool Busy() const {
        if (file) return true;
        for (auto page:pages) if (page) return true;
        return false;
    }
    void AbortPages(LONG id=0) {
        for (auto& page:pages) if (page && (!id || page->id==id)) Stop(page);
    }
    void Close() {
        window=nullptr;
        AbortPages();
        Stop(file);
        if (controller) controller->Close();
        view.Reset();
        controller.Reset();
        env.Reset();
    }
    HRESULT Start() {
        auto create=WebLoader();
        wchar_t dir[MAX_PATH];
        TRY_VIEW(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,dir));
        if (!create || !PathAppendW(dir,L"WispWall\\Catalog")) return E_FAIL;
        return create(nullptr,dir,nullptr,this);
    }
    HRESULT Report(HRESULT hr) {
        if (window && FAILED(hr)) PostMessageW(window,failure,0,0);
        return S_OK;
    }
    HRESULT Connect(ICoreWebView2Environment* environment) {
        TRY_VIEW(environment->QueryInterface(IID_ICoreWebView2Environment10,&env));
        ComPtr<ICoreWebView2ControllerOptions> options;
        TRY_VIEW(env->CreateCoreWebView2ControllerOptions(&options));
        TRY_VIEW(options->put_IsInPrivateModeEnabled(TRUE));
        return env->CreateCoreWebView2ControllerWithOptions(window,options.Get(),this);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Environment* e) override {
        return window ? Report(FAILED(hr) ? hr : e ? Connect(e) : E_FAIL) : S_OK;
    }

    void Layout() {
        if (!controller || !window) return;
        RECT r{};
        GetClientRect(window,&r);
        BOOL show=IsWindowVisible(window) && !IsIconic(GetAncestor(window,GA_ROOT)) && !IsRectEmpty(&r);
        // During a live resize WM_SIZE and the parent both call Layout. Keep
        // the hidden grid at its old size so it won't fetch more thumbnails.
        if (show && !EqualRect(&viewport,&r) && SUCCEEDED(controller->put_Bounds(r))) viewport=r;
        if (visible!=show && SUCCEEDED(controller->put_IsVisible(show))) visible=show;
        POINT origin{};
        if (show && ClientToScreen(window,&origin) &&
            (origin.x!=screenOrigin.x || origin.y!=screenOrigin.y) &&
            SUCCEEDED(controller->NotifyParentWindowPositionChanged())) screenOrigin=origin;
    }
    HRESULT Mount(ICoreWebView2Controller* c) {
        controller=c;
        ComPtr<ICoreWebView2> base;
        TRY_VIEW(c->get_CoreWebView2(&base));
        TRY_VIEW(base->QueryInterface(IID_ICoreWebView2_8,&view));
        ComPtr<ICoreWebView2Settings> settings;
        TRY_VIEW(view->get_Settings(&settings));
        TRY_VIEW(settings->put_AreHostObjectsAllowed(FALSE));
        TRY_VIEW(settings->put_IsWebMessageEnabled(TRUE));
        TRY_VIEW(settings->put_AreDefaultContextMenusEnabled(FALSE));
        TRY_VIEW(settings->put_AreDevToolsEnabled(FALSE));
        TRY_VIEW(settings->put_IsStatusBarEnabled(FALSE));
        TRY_VIEW(view->put_IsMuted(TRUE));
        EventRegistrationToken token{};
        TRY_VIEW(c->add_AcceleratorKeyPressed(this,&token));
        TRY_VIEW(view->add_NavigationStarting(this,&token));
        TRY_VIEW(view->add_NewWindowRequested(this,&token));
        TRY_VIEW(view->add_DownloadStarting(this,&token));
        TRY_VIEW(view->add_WebMessageReceived(this,&token));
        Layout();
        if (GetFocus()==window) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        navigating=true;
        return Navigate(view.Get());
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Controller* c) override {
        return window ? Report(FAILED(hr) ? hr : c ? Mount(c) : E_FAIL) : S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* e) override {
        if (!navigating) e->put_Cancel(TRUE);
        navigating=false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* e) override {
        return e->put_Handled(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs* e) override {
        return e->put_Cancel(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller*,ICoreWebView2AcceleratorKeyPressedEventArgs* e) override {
        // Browser accelerators can consume Ctrl+Tab before the DOM sees it.
        // Queue the switch so we never re-enter WebView2 in its key callback.
        COREWEBVIEW2_KEY_EVENT_KIND kind{};
        UINT key=0;
        if (!window || FAILED(e->get_KeyEventKind(&kind)) || kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN ||
            !(GetKeyState(VK_CONTROL)&0x8000) || (GetKeyState(VK_MENU)&0x8000) ||
            FAILED(e->get_VirtualKey(&key))) return S_OK;
        if (key==VK_TAB) key=(GetKeyState(VK_SHIFT)&0x8000) ? '1' : '3';
        if (key<'1' || key>'3') return S_OK;
        e->put_Handled(TRUE);
        PostMessageW(window,changeTab,key-'1',0);
        return S_OK;
    }
    void Reply(LONG id,const wchar_t* type,const wchar_t* payload) {
        if (!view) return;
        size_t n=wcslen(payload)+64;
        auto out=new(std::nothrow) wchar_t[n];
        if (!out) return;
        StringCchPrintfW(out,n,L"%ld\t%ls\t%ls",id,type,payload);
        view->PostWebMessageAsString(out);
        delete[] out;
    }
    void Notify(UINT message,LONG token) {
        // An aborted worker may still post completion after its slot has
        // been reused. Match the worker token, not a URL or JS request id.
        if (file && token==file->token) return Deliver(file,message);
        for (auto& page:pages)
            if (page && token==page->token) return Deliver(page,message);
    }
    void Deliver(Job*& slot,UINT message) {
        if (message==online::progress) {
            wchar_t sizes[64];
            StringCchPrintfW(sizes,64,L"%ld\t%ld",slot->received,slot->total);
            Reply(slot->id,L"progress",sizes);
            return;
        }
        LONG done=InterlockedCompareExchange(&slot->done,0,0);
        if (!done) return;
        Job* j=slot;
        slot=nullptr;
        if (done<0) Reply(j->id,L"error",j->error);
        else if (!j->download) Reply(j->id,L"ok",j->text);
        else if (ImportOnline(j->path)) Reply(j->id,L"ok",j->path);
        else Reply(j->id,L"error",L"已保存到本地。请检查显示器、壁纸库容量和播放设置。");
        j->Release();
    }

    void Message(wchar_t* msg) {
        if (!wcscmp(msg,L"ready")) {
            ready=true;
            view->PostWebMessageAsString(*search ? search : snapshot ? snapshot : L"restore\t");
            SendVisits(view.Get());
            search[0]=0;
            delete[] snapshot;
            snapshot=nullptr;
            if (!(GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE)) view->PostWebMessageAsString(L"hide");
            return;
        }
        if (!wcsncmp(msg,L"restore\t",8)) {
            if (GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE) return;
            size_t n=wcslen(msg)+1;
            if (n>1048576) return;
            auto copy=new(std::nothrow) wchar_t[n];
            if (!copy) return;
            StringCchCopyW(copy,n,msg);
            delete[] snapshot;
            snapshot=copy;
            SetTimer(window,idleTimer,idleMs,nullptr);
            return;
        }
        if (!wcscmp(msg,L"cancel")) { Stop(file); return; }
        if (!wcscmp(msg,L"abort")) { AbortPages(); return; }
        if (!wcsncmp(msg,L"abort\t",6)) {
            wchar_t* end=nullptr;
            LONG id=wcstol(msg+6,&end,10);
            if (id>0 && !*end) AbortPages(id);
            return;
        }
        if (!wcscmp(msg,L"library")) { PostMessageW(window,changeTab,libraryAction,0); return; }
        if (!wcscmp(msg,L"space") || !wcsncmp(msg,L"space\t",6)) {
            VisitSpace(msg[5]?msg+6:nullptr);
            PostMessageW(window,changeTab,spaceAction,0);
            return;
        }
        if (!wcsncmp(msg,L"tab:",4) && msg[4]>=L'0' && msg[4]<=L'2' && !msg[5]) {
            PostMessageW(window,changeTab,msg[4]-L'0',0);
            return;
        }
        if (!wcscmp(msg,L"folder")) {
            wchar_t dir[MAX_PATH];
            if (online::Directory(dir)) ShellExecuteW(window,L"open",dir,nullptr,nullptr,SW_SHOWNORMAL);
            return;
        }
        if (!wcsncmp(msg,L"open\t",5) && online::Allowed(msg+5)) {
            ShellExecuteW(window,L"open",msg+5,nullptr,nullptr,SW_SHOWNORMAL);
            return;
        }
        bool save=!wcsncmp(msg,L"save\t",5);
        if (!save && wcsncmp(msg,L"get\t",4)) return;
        wchar_t* tail=nullptr;
        LONG id=wcstol(msg+(save?5:4),&tail,10);
        if (id<=0 || *tail!=L'\t') return;
        auto url=tail+1;
        auto title=wcschr(url,L'\t');
        if (title) *title++=0;
        if (file && file->id==id) return; // Ignore duplicate in-flight requests.
        if (save && file) { Reply(id,L"error",L"请先完成当前下载。"); return; }
        Job** freeSlot=save ? &file : nullptr;
        for (auto& page:pages) {
            if (page && page->id==id) return;
            if (!page && !freeSlot) freeSlot=&page;
        }
        if (!freeSlot) { Reply(id,L"error",L"正在加载其他壁纸，请稍后重试。"); return; }
        Job*& slot=*freeSlot;
        slot=new(std::nothrow) Job;
        if (!slot) { Reply(id,L"error",L"内存不足。"); return; }
        slot->window=window;
        slot->download=save;
        slot->id=id;
        if (title) StringCchCopyNW(slot->title,ARRAYSIZE(slot->title),title,ARRAYSIZE(slot->title)-1);
        if (FAILED(StringCchCopyW(slot->url,ARRAYSIZE(slot->url),url)) || !slot->Start()) {
            Reply(id,L"error",*slot->error ? slot->error : L"链接过长。");
            Stop(slot);
        }
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* e) override {
        wchar_t* src=nullptr;
        wchar_t* msg=nullptr;
        if (window && SUCCEEDED(e->get_Source(&src)) && src && !wcscmp(src,L"about:blank") &&
            SUCCEEDED(e->TryGetWebMessageAsString(&msg)) && msg) Message(msg);
        CoTaskMemFree(msg);
        CoTaskMemFree(src);
        return S_OK;
    }
};
#undef TRY_VIEW

Catalog* Panel(HWND w) {
    return w ? reinterpret_cast<Catalog*>(GetWindowLongPtrW(w,GWLP_USERDATA)) : nullptr;
}

void ReleasePanel(HWND w) {
    KillTimer(w,idleTimer);
    if (auto c=Panel(w)) {
        SetWindowLongPtrW(w,GWLP_USERDATA,0);
        c->Close();
        c->Release();
    }
}
LRESULT CALLBACK OnlineProc(HWND w,UINT msg,WPARAM a,LPARAM b) {
    auto c=Panel(w);
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(w,&ps);
        RECT r{};
        GetClientRect(w,&r);
        SetDCBrushColor(dc,RGB(245,246,250));
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (!c || !c->ready) {
            SetBkMode(dc,TRANSPARENT);
            SetTextColor(dc,RGB(85,97,120));
            auto font=SendMessageW(GetParent(w),WM_GETFONT,0,0);
            if (font) SelectObject(dc,reinterpret_cast<HFONT>(font));
            DrawTextW(dc,c ? L"正在打开在线壁纸…" : L"在线壁纸启动失败，请检查 WebView2 运行时后重新打开此标签。",
                      -1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        }
        EndPaint(w,&ps);
        return 0;
    }
    case WM_TIMER:
        if (a==idleTimer && c && !c->Busy() && snapshot &&
            !(GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE)) ReleasePanel(w);
        return 0;
    case WM_DESTROY:
        browser=nullptr;
        *visited=0;
        ReleasePanel(w);
        delete[] snapshot;
        snapshot=nullptr;
        return 0;
    case changeTab:
        if (!c || !(GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE)) return 0;
        if (a==libraryAction) ReturnToLibrary();
        else if (a==spaceAction) OpenSpace();
        else if (a<3) SwitchTab(static_cast<int>(a));
        return 0;
    case failure:
        ReleasePanel(w);
        InvalidateRect(w,nullptr,FALSE);
        return 0;
    }
    if (c) switch (msg) {
    case WM_SIZE:
    case WM_DPICHANGED_AFTERPARENT:
    case WM_MOVE:
        c->Layout();
        return 0;
    case WM_SETFOCUS:
        if (c->controller) c->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case online::progress:
    case online::finished:
        c->AddRef();
        c->Notify(msg,static_cast<LONG>(a));
        c->Release();
        return 0;
    }
    return DefWindowProcW(w,msg,a,b);
}
} // namespace

bool OnlineDownloading() {
    auto c=Panel(browser);
    return c && c->file;
}
void RememberSpace(const wchar_t* media) {
    constexpr wchar_t prefix[]=L"https://media.wallpaperengine.space/wallpapers/";
    if (!media || wcsncmp(media,prefix,ARRAYSIZE(prefix)-1) || !online::Allowed(media) ||
        wcsstr(visited,media)) return;
    if (!*visited) StringCchCopyW(visited,ARRAYSIZE(visited),L"visited");
    if (wcslen(visited)+wcslen(media)+2>ARRAYSIZE(visited)) return;
    StringCchCatW(visited,ARRAYSIZE(visited),L"\t");
    StringCchCatW(visited,ARRAYSIZE(visited),media);
}
void LayoutOnline(RECT bounds) {
    Position(bounds);
    if (auto c=Panel(browser)) c->Layout();
}
void SearchOnline(const wchar_t* query) {
    auto c=Panel(browser);
    if (!c) return;
    if (!query || !*query) { c->search[0]=0; return; }
    // A long visit to Space may have released the hidden catalog. Queue only
    // the latest title until the bundled page reports ready on its next mount.
    StringCchCopyW(c->search,ARRAYSIZE(c->search),L"search\t");
    StringCchCatNW(c->search,ARRAYSIZE(c->search),query,80);
    auto last=c->search+wcslen(c->search)-1;
    if (IS_HIGH_SURROGATE(*last)) *last=0;
    if (c->ready && c->view) {
        c->view->PostWebMessageAsString(c->search);
        c->search[0]=0;
    }
}
void HideOnline() {
    if (!browser || !(GetWindowLongPtrW(browser,GWL_STYLE)&WS_VISIBLE)) return;
    auto c=Panel(browser);
    if (c && c->ready) c->view->PostWebMessageAsString(L"hide");
    ShowWindow(browser,SW_HIDE);
    if (c) c->Layout();
}
void ShowOnline(HWND owner,RECT bounds) {
    if (!browser) {
        WNDCLASSW wc{};
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpfnWndProc=OnlineProc;
        wc.lpszClassName=catalogClass;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        browser=CreateWindowExW(0,catalogClass,L"在线壁纸",
            WS_CHILD|WS_TABSTOP|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
            0,0,0,0,owner,nullptr,wc.hInstance,nullptr);
        if (!browser) return;
    }
    KillTimer(browser,idleTimer);
    Position(bounds);
    ShowWindow(browser,SW_SHOWNA);
    auto c=Panel(browser);
    if (!c) {
        c=new(std::nothrow) Catalog;
        if (!c) return;
        SetWindowLongPtrW(browser,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(c));
        c->window=browser;
        c->Report(c->Start());
        InvalidateRect(browser,nullptr,FALSE);
    } else {
        c->Layout();
        if (c->ready) {
            delete[] snapshot;
            snapshot=nullptr;
            c->view->PostWebMessageAsString(L"show");
            SendVisits(c->view.Get());
        }
    }
    if (GetActiveWindow()==owner) SetFocus(browser);
}
#endif
