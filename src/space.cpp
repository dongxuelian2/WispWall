#include "ui.h"
#include <cwchar>
#include <strsafe.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <new>

#ifdef WISPWALL_WEB
#include "web_loader.h"
#include "online_fetch.h"
#include <wrl/client.h>
#include <shlobj.h>

namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t spaceClass[]=L"WispWall.Space";
constexpr wchar_t home[]=L"https://www.wallpaperengine.space/zh-cn";
constexpr UINT follow=WM_APP+151, tabKey=WM_APP+152;
enum Action { Leave=4100, Back, Forward, Refresh, Home, External, Match, Save };
HWND panel;
wchar_t recent[2048]=L"https://www.wallpaperengine.space/zh-cn";

bool Starts(const wchar_t* url,const wchar_t* prefix) {
    return url && !_wcsnicmp(url,prefix,wcslen(prefix));
}
bool SpaceUrl(const wchar_t* url) {
    return (Starts(url,L"https://www.wallpaperengine.space/") ||
            Starts(url,L"https://wallpaperengine.space/")) &&
        !wcspbrk(url,L"\r\n\t\"\\") && wcslen(url)<ARRAYSIZE(recent);
}
bool Workshop(const wchar_t* url) {
    return (Starts(url,L"https://steamcommunity.com/sharedfiles/filedetails/") ||
            Starts(url,L"https://steamcommunity.com/workshop/")) &&
        !wcspbrk(url,L"\r\n\t\"\\");
}
// Only the top-level address is used. The page never supplies a command,
// filename or download URL to the native catalog.
bool SearchWords(const wchar_t* url,wchar_t (&query)[81]) {
    query[0]=0;
    if (!SpaceUrl(url)) return false;
    auto path=wcschr(url+8,L'/');
    auto end=path+wcscspn(path,L"?#");
    constexpr wchar_t section[]=L"/wallpaper/";
    auto start=wcsstr(path,section);
    if (!start || start>=end) return false;
    start+=ARRAYSIZE(section)-1;
    if (start>=end) return false;
    auto n=wcscspn(start,L"/?#");
    if (!n || n>=512) return false;
    wchar_t slug[512];
    StringCchCopyNW(slug,ARRAYSIZE(slug),start,n);
    if (wcschr(slug,L'%') && FAILED(UrlUnescapeW(slug,nullptr,nullptr,
                       URL_UNESCAPE_INPLACE|URL_UNESCAPE_AS_UTF8))) return false;
    if (Starts(slug,L"elaina-")) StringCchCopyW(slug,ARRAYSIZE(slug),L"Elaina");
    int out=0;
    for (auto p=slug; *p && out<80; ++p) {
        wchar_t c=*p;
        if ((c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') ||
            (c>=L'0' && c<=L'9') || (c>=0x3400 && c<=0x9fff)) query[out++]=c;
        else if (out && query[out-1]!=L' ') query[out++]=L' ';
    }
    if (out && query[out-1]==L' ') --out;
    query[out]=0;
    return out!=0;
}

constexpr wchar_t mediaPrefix[]=L"https://media.wallpaperengine.space/wallpapers/";
// Compare the public page path with the request actually made by the player.
// Never invent an endpoint, extract a page's HTML, or probe alternate files.
bool SamePreview(const wchar_t* page,const wchar_t* media) {
    if (!SpaceUrl(page) || !Starts(media,mediaPrefix) || !online::Allowed(media)) return false;
    const wchar_t* path=wcschr(page+8,L'/');
    const wchar_t* slug=wcsstr(path,L"/wallpaper/");
    if (!slug || slug>=path+wcscspn(path,L"?#")) return false;
    slug+=11;
    size_t length=wcscspn(slug,L"/?#");
    if (!length || length>255 || (slug[length]==L'/' && slug[length+1] &&
        slug[length+1]!=L'?' && slug[length+1]!=L'#')) return false;
    auto name=wcsrchr(media,L'/')+1;
    return wcslen(name)==length+4 && !wcsncmp(slug,name,length) && !wcscmp(name+length,L".mp4");
}

constexpr COLORREF paper=RGB(245,246,250), white=RGB(255,255,255),
    ink=RGB(28,34,51), muted=RGB(83,94,116), accent=RGB(72,69,201),
    line=RGB(218,223,233);
constexpr int bar=54, foot=30, twoRows=720;
int Dips(int v) { return MulDiv(v,GetDpiForWindow(panel),96); }
bool HasStatus();
RECT WebRect() {
    RECT r{};
    GetClientRect(panel,&r);
    r.top=Dips(r.right<Dips(twoRows) ? bar+40 : bar);
    if (HasStatus()) r.bottom-=Dips(foot);
    if (r.bottom<r.top) r.bottom=r.top;
    return r;
}
#define CHECK_SPACE(call) do { HRESULT status_=(call); if (FAILED(status_)) return status_; } while (0)
#define SPACE_EVENTS(X) \
    X(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler) \
    X(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler) \
    X(ICoreWebView2NavigationStartingEventHandler) \
    X(ICoreWebView2NavigationCompletedEventHandler) \
    X(ICoreWebView2SourceChangedEventHandler) \
    X(ICoreWebView2HistoryChangedEventHandler) \
    X(ICoreWebView2NewWindowRequestedEventHandler) \
    X(ICoreWebView2LaunchingExternalUriSchemeEventHandler) \
    X(ICoreWebView2WebResourceResponseReceivedEventHandler) \
    X(ICoreWebView2PermissionRequestedEventHandler) \
    X(ICoreWebView2DownloadStartingEventHandler) \
    X(ICoreWebView2AcceleratorKeyPressedEventHandler)
#define BASE(T) T,
struct Site final : SPACE_EVENTS(BASE) ICoreWebView2ProcessFailedEventHandler {
#undef BASE
    LONG refs=1;
    HWND window=nullptr;
    RECT viewport{};
    POINT screenOrigin{LONG_MIN,LONG_MIN};
    int visible=-1;
    ComPtr<ICoreWebView2Environment10> env;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2_18> view;
    wchar_t pending[2048]{};
    const wchar_t* error=nullptr;
    bool loading=true, restart=false;
    int status=0;
    UINT64 nav=0;
    wchar_t media[2048]{}, notice[240]{};
    online::Job* file=nullptr;
    bool CanSave() const {
        return !loading && !error && SamePreview(recent,media);
    }
    void StopJob() {
        if (file) { file->Cancel(); file->Release(); file=nullptr; }
    }
    void Notify(UINT message,LONG token) {
        if (!file || file->token!=token) return;
        if (message==online::progress) {
            LONG count=InterlockedCompareExchange(&file->received,0,0);
            LONG total=InterlockedCompareExchange(&file->total,0,0);
            if (total>0) StringCchPrintfW(notice,ARRAYSIZE(notice),L"正在保存预览  %lld%%   ·   %ld / %ld KB",
                                        100LL*count/total,count/1024,total/1024);
            else StringCchPrintfW(notice,ARRAYSIZE(notice),L"正在保存预览  %ld KB",count/1024);
            RECT r=WebRect();
            r.top=r.bottom;
            r.bottom+=Dips(foot);
            InvalidateRect(window,&r,FALSE);
            return;
        }
        auto done=InterlockedCompareExchange(&file->done,0,0);
        if (!done) return;
        auto job=file;
        file=nullptr;
        AddRef(); // ImportOnline can synchronously close this panel.
        if (done<0) StringCchCopyW(notice,ARRAYSIZE(notice),job->error);
        else StringCchCopyW(notice,ARRAYSIZE(notice),ImportOnline(job->path) ?
            L"" : L"已保存预览，请从本地壁纸库手动应用。");
        job->Release();
        Update();
        Release();
    }
    void SaveMedia() {
        if (file) {
            StopJob();
            notice[0]=0;
            Update();
            return;
        }
        if (!CanSave()) return;
        file=new(std::nothrow) online::Job;
        if (file) {
            file->window=window;
            file->download=true;
            StringCchCopyW(file->url,ARRAYSIZE(file->url),media);
            auto name=wcsrchr(media,L'/')+1;
            auto len=wcslen(name)-4;
            if (len>=ARRAYSIZE(file->title)) len=ARRAYSIZE(file->title)-1;
            StringCchCopyNW(file->title,ARRAYSIZE(file->title),name,len);
            for (auto p=file->title; *p; ++p) if (*p==L'-'||*p==L'_') *p=L' ';
            StringCchCopyW(notice,ARRAYSIZE(notice),L"正在保存预览…");
            if (!file->Start()) {
                StringCchCopyW(notice,ARRAYSIZE(notice),file->error);
                StopJob();
            }
        } else StringCchCopyW(notice,ARRAYSIZE(notice),L"没有足够的内存来保存预览。");
        Update();
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender,ICoreWebView2WebResourceResponseReceivedEventArgs* e) override {
        if (!window || error || *media || !wcsstr(recent,L"/wallpaper/")) return S_OK;
        ComPtr<ICoreWebView2WebResourceRequest> request;
        if (FAILED(e->get_Request(&request))) return S_OK;
        wchar_t* url=nullptr;
        request->get_Uri(&url);
        if (SamePreview(recent,url)) {
            ComPtr<ICoreWebView2WebResourceResponseView> response;
            ComPtr<ICoreWebView2HttpResponseHeaders> headers;
            wchar_t *type=nullptr,*source=nullptr,*method=nullptr;
            int code=0;
            request->get_Method(&method);
            sender->get_Source(&source);
            if (method && !wcscmp(method,L"GET") && SamePreview(source,url) &&
                SUCCEEDED(e->get_Response(&response)) && SUCCEEDED(response->get_StatusCode(&code)) &&
                (code==200 || code==206) && SUCCEEDED(response->get_Headers(&headers)) &&
                SUCCEEDED(headers->GetHeader(L"Content-Type",&type)) &&
                type && (!_wcsicmp(type,L"video/mp4") || Starts(type,L"video/mp4;")) &&
                SUCCEEDED(StringCchCopyW(media,ARRAYSIZE(media),url))) {
                if (CanSave()) RememberSpace(media);
                Update();
            }
            CoTaskMemFree(method);
            CoTaskMemFree(source);
            CoTaskMemFree(type);
        }
        CoTaskMemFree(url);
        return S_OK;
    }


    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n=InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid==IID_IUnknown) *out=static_cast<ICoreWebView2ProcessFailedEventHandler*>(this);
#define AS(T) else if (iid==IID_##T) *out=static_cast<T*>(this);
        SPACE_EVENTS(AS)
        AS(ICoreWebView2ProcessFailedEventHandler)
#undef AS
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    void Close() {
        window=nullptr;
        StopJob();
        if (controller) controller->Close();
        view.Reset();
        controller.Reset();
        env.Reset();
    }
    void Layout() {
        if (!controller || !window) return;
        auto r=WebRect();
        BOOL show=(!error || status==429 || status==403) && !IsRectEmpty(&r) &&
            IsWindowVisible(window) && !IsIconic(GetAncestor(window,GA_ROOT));
        if (show && !EqualRect(&viewport,&r) && SUCCEEDED(controller->put_Bounds(r))) viewport=r;
        if (visible!=show && SUCCEEDED(controller->put_IsVisible(show))) visible=show;
        POINT origin{};
        if (show && ClientToScreen(window,&origin) &&
            (origin.x!=screenOrigin.x || origin.y!=screenOrigin.y) &&
            SUCCEEDED(controller->NotifyParentWindowPositionChanged())) screenOrigin=origin;
    }
    void Update() {
        if (!window) return;
        BOOL back=FALSE,forward=FALSE;
        if (view) {
            view->get_CanGoBack(&back);
            view->get_CanGoForward(&forward);
        }
        EnableWindow(GetDlgItem(window,Back),back);
        EnableWindow(GetDlgItem(window,Forward),forward);
        wchar_t query[81];
        bool detail=SearchWords(recent,query);
        SetDlgItemTextW(window,Match,detail ? L"查找同名 MP4" : L"在线搜索 MP4");
        SetDlgItemTextW(window,Save,file ? L"取消保存" : L"保存预览并应用");
        EnableWindow(GetDlgItem(window,Save),file || CanSave());
        Layout();
        InvalidateRect(window,nullptr,FALSE);
    }
    HRESULT Report(HRESULT result) {
        if (window && FAILED(result)) {
            error=L"浏览器启动失败，请检查 Microsoft Edge WebView2 运行时后刷新。";
            restart=true;
            loading=false;
            Layout();
            Update();
        }
        return S_OK;
    }
    HRESULT Start() {
        auto create=WebLoader();
        wchar_t dir[MAX_PATH];
        CHECK_SPACE(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,dir));
        if (!create || !PathAppendW(dir,L"WispWall\\Space")) return E_FAIL;
        return create(nullptr,dir,nullptr,this);
    }
    HRESULT Connect(ICoreWebView2Environment* e) {
        CHECK_SPACE(e->QueryInterface(IID_ICoreWebView2Environment10,&env));
        ComPtr<ICoreWebView2ControllerOptions> options;
        CHECK_SPACE(env->CreateCoreWebView2ControllerOptions(&options));
        CHECK_SPACE(options->put_IsInPrivateModeEnabled(TRUE));
        return env->CreateCoreWebView2ControllerWithOptions(window,options.Get(),this);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Environment* e) override {
        return window ? Report(FAILED(hr) ? hr : e ? Connect(e) : E_FAIL) : S_OK;
    }
    HRESULT Mount(ICoreWebView2Controller* c) {
        controller=c;
        ComPtr<ICoreWebView2> base;
        CHECK_SPACE(c->get_CoreWebView2(&base));
        CHECK_SPACE(base->QueryInterface(IID_ICoreWebView2_18,&view));
        ComPtr<ICoreWebView2Settings> settings;
        CHECK_SPACE(view->get_Settings(&settings));
        CHECK_SPACE(settings->put_AreHostObjectsAllowed(FALSE));
        CHECK_SPACE(settings->put_IsWebMessageEnabled(FALSE));
        CHECK_SPACE(settings->put_AreDefaultScriptDialogsEnabled(FALSE));
        CHECK_SPACE(settings->put_AreDevToolsEnabled(FALSE));
        CHECK_SPACE(settings->put_AreDefaultContextMenusEnabled(FALSE));
        CHECK_SPACE(settings->put_IsBuiltInErrorPageEnabled(FALSE));
        CHECK_SPACE(view->put_IsMuted(TRUE));
        EventRegistrationToken token{};
        CHECK_SPACE(c->add_AcceleratorKeyPressed(this,&token));
        CHECK_SPACE(view->add_NavigationStarting(this,&token));
        CHECK_SPACE(view->add_NavigationCompleted(this,&token));
        CHECK_SPACE(view->add_SourceChanged(this,&token));
        CHECK_SPACE(view->add_HistoryChanged(this,&token));
        CHECK_SPACE(view->add_NewWindowRequested(this,&token));
        CHECK_SPACE(view->add_PermissionRequested(this,&token));
        CHECK_SPACE(view->add_LaunchingExternalUriScheme(this,&token));
        CHECK_SPACE(view->add_WebResourceResponseReceived(this,&token));
        CHECK_SPACE(view->add_DownloadStarting(this,&token));
        CHECK_SPACE(view->add_ProcessFailed(this,&token));
        Layout();
        return view->Navigate(recent);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Controller* c) override {
        if (!window) {
            if (c) c->Close();
            return S_OK;
        }
        return Report(FAILED(hr) ? hr : c ? Mount(c) : E_FAIL);
    }
    void Request(const wchar_t* url) {
        if (!window || !(SpaceUrl(url) || Workshop(url))) return;
        if (SUCCEEDED(StringCchCopyW(pending,ARRAYSIZE(pending),url))) PostMessageW(window,follow,0,0);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* e) override {
        wchar_t* url=nullptr;
        e->get_Uri(&url);
        if (!window || !SpaceUrl(url)) {
            e->put_Cancel(TRUE);
            BOOL user=FALSE,redirect=TRUE;
            e->get_IsUserInitiated(&user);
            e->get_IsRedirected(&redirect);
            if (user && !redirect && Workshop(url)) Request(url);
        } else {
            e->get_NavigationId(&nav);
            StringCchCopyW(recent,ARRAYSIZE(recent),url);
            media[0]=0;
            if (!file) notice[0]=0;
            error=nullptr;
            loading=true;
            status=0;
            Layout();
            Update();
        }
        CoTaskMemFree(url);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* e) override {
        UINT64 id=0;
        e->get_NavigationId(&id);
        if (!window || id!=nav) return S_OK;
        BOOL ok=FALSE;
        e->get_IsSuccess(&ok);
        ComPtr<ICoreWebView2NavigationCompletedEventArgs2> info;
        if (SUCCEEDED(e->QueryInterface(IID_ICoreWebView2NavigationCompletedEventArgs2,&info)))
            info->get_HttpStatusCode(&status);
        loading=false;
        if (!ok || status>=400) {
            error=status==429 ? L"原站正在验证或限制访问。请在页面内完成验证，或稍后刷新。" :
                  status==403 ? L"原站拒绝了当前访问，请尝试用浏览器打开。" :
                  L"暂时无法打开原站，请检查网络后刷新。";
        }
        if (CanSave()) RememberSpace(media);
        Layout();
        Update();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender,ICoreWebView2SourceChangedEventArgs*) override {
        if (!window) return S_OK;
        wchar_t* url=nullptr;
        sender->get_Source(&url);
        if (SpaceUrl(url)) StringCchCopyW(recent,ARRAYSIZE(recent),url);
        CoTaskMemFree(url);
        if (!SamePreview(recent,media)) media[0]=0;
        Update();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,IUnknown*) override {
        Update();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* e) override {
        e->put_Handled(TRUE);
        BOOL user=FALSE;
        e->get_IsUserInitiated(&user);
        if (user && window) {
            wchar_t* url=nullptr;
            e->get_Uri(&url);
            Request(url);
            CoTaskMemFree(url);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2LaunchingExternalUriSchemeEventArgs* e) override {
        return e->put_Cancel(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs* e) override {
        return e->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs* e) override {
        e->put_Handled(TRUE);
        return e->put_Cancel(TRUE);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*,ICoreWebView2ProcessFailedEventArgs* e) override {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
        if (window && SUCCEEDED(e->get_ProcessFailedKind(&kind)) &&
            (kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
             kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)) {
            error=L"原站页面已停止响应，请刷新重试。";
            restart=true;
            loading=false;
            Layout();
            Update();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller*,ICoreWebView2AcceleratorKeyPressedEventArgs* e) override {
        COREWEBVIEW2_KEY_EVENT_KIND kind{};
        UINT key=0;
        if (!window || FAILED(e->get_KeyEventKind(&kind)) || kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN ||
            !(GetKeyState(VK_CONTROL)&0x8000) || (GetKeyState(VK_MENU)&0x8000) ||
            FAILED(e->get_VirtualKey(&key))) return S_OK;
        if (key==VK_TAB) key=(GetKeyState(VK_SHIFT)&0x8000) ? '1' : '3';
        if (key<'1' || key>'4') return S_OK;
        e->put_Handled(TRUE);
        PostMessageW(window,tabKey,key-'1',0);
        return S_OK;
    }
};
#undef SPACE_EVENTS
#undef CHECK_SPACE

Site* site;
bool HasStatus() { return site && (*site->notice || site->error); }
void ReleaseSite() {
    auto old=site;
    site=nullptr;
    if (old) { old->Close(); old->Release(); }
}
void StartSite() {
    ReleaseSite();
    site=new(std::nothrow) Site;
    if (site) {
        site->window=panel;
        site->Update();
        site->Report(site->Start());
    }
    InvalidateRect(panel,nullptr,FALSE);
}
void OpenBrowser(const wchar_t* url) {
    if (SpaceUrl(url) || Workshop(url)) ShellExecuteW(panel,L"open",url,nullptr,nullptr,SW_SHOWNORMAL);
}
void ActionClick(int id) {
    if (id==Save && site) { site->SaveMedia(); return; }
    if (id==Leave) { LeaveSpace(); return; }
    if (id==Match) {
        wchar_t query[81];
        LeaveSpace(SearchWords(recent,query) ? query : nullptr);
        return;
    }
    if (id==External) { OpenBrowser(recent); return; }
    if (id==Home) StringCchCopyW(recent,ARRAYSIZE(recent),home);
    if ((id==Home || id==Refresh) && (!site || site->restart || !site->view)) {
        StartSite();
        return;
    }
    if (!site || !site->view) return;
    switch (id) {
    case Back: site->view->GoBack(); break;
    case Forward: site->view->GoForward(); break;
    case Refresh: site->view->Reload(); break;
    case Home: site->view->Navigate(home); break;
    }
}

// Compact widths fit every action in one row at 750 DIP, including the
// browser fallback when the source site rejects an embedded request.
constexpr struct Button { const wchar_t* caption; int width,compact; } actions[]={
    {L"‹  返回在线库",116,110}, {L"后退",54,48}, {L"前进",54,48},
    {L"刷新",54,48}, {L"主页",54,48}, {L"浏览器打开",112,100},
    {L"在线搜索 MP4",132,120}, {L"保存预览并应用",142,130}
};
HFONT font;
int fontDpi,toolbarWidth;
void PlaceActions() {
    if (!panel) return;
    int dpi=GetDpiForWindow(panel);
    auto r=WebRect();
    if (toolbarWidth==r.right && fontDpi==dpi) return;
    toolbarWidth=r.right;
    if (fontDpi!=dpi) {
        if (font) DeleteObject(font);
        font=CreateFontW(-Dips(14),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                         CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        fontDpi=dpi;
    }
    const bool narrow=r.right<Dips(804), stack=r.right<Dips(twoRows);
    const int margin=narrow?12:14, gap=narrow?6:8;
    auto width=[&](int i){
        auto& b=actions[i-Leave];
        return narrow ? b.compact : b.width;
    };
    int left=margin, right=margin;
    for (int i=Leave;i<=Home;++i) {
        SetWindowPos(GetDlgItem(panel,i),nullptr,Dips(left),Dips(10),Dips(width(i)),Dips(34),
                     SWP_NOACTIVATE|SWP_NOZORDER);
        left+=width(i)+(i==Leave ? margin : 4);
    }
    for (int i=Save;i>=External;--i) {
        right+=width(i);
        SetWindowPos(GetDlgItem(panel,i),nullptr,r.right-Dips(right),Dips(stack?50:10),Dips(width(i)),Dips(34),
                     SWP_NOACTIVATE|SWP_NOZORDER);
        right+=gap;
    }
    InvalidateRect(panel,nullptr,FALSE);
}
void TextLine(HDC dc,RECT r,COLORREF color,const wchar_t* text) {
    SetBkMode(dc,TRANSPARENT);
    if (font) SelectObject(dc,font);
    SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
}
void DrawButton(const DRAWITEMSTRUCT& item) {
    HDC dc=item.hDC;
    int state=SaveDC(dc);
    bool down=item.itemState&ODS_SELECTED;
    bool disabled=item.itemState&ODS_DISABLED;
    bool primary=!disabled && item.CtlID==Save;
    RECT r=item.rcItem;
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,white);
    FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc,primary ? (down ? RGB(49,47,156) : accent) :
                        down ? RGB(226,229,249) : paper);
    SetDCPenColor(dc,primary ? accent : paper);
    RoundRect(dc,r.left,r.top,r.right,r.bottom,Dips(14),Dips(14));
    wchar_t caption[40];
    GetWindowTextW(item.hwndItem,caption,ARRAYSIZE(caption));
    bool action=item.CtlID==Leave || item.CtlID==Match;
    TextLine(dc,r,disabled ? RGB(158,165,181) : primary ? white : action ? accent : ink,caption);
    if (item.itemState&ODS_FOCUS) { InflateRect(&r,-3,-3); DrawFocusRect(dc,&r); }
    RestoreDC(dc,state);
}
void PaintPanel(HWND w) {
    PAINTSTRUCT ps{};
    HDC dc=BeginPaint(w,&ps);
    RECT all{};
    GetClientRect(w,&all);
    RECT page=WebRect();
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,white);
    FillRect(dc,&all,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    RECT divider{0,page.top-1,all.right,page.top};
    SetDCBrushColor(dc,line);
    FillRect(dc,&divider,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    RECT title{Dips(376),0,all.right-Dips(420),page.top};
    if (title.right-title.left>Dips(152)) TextLine(dc,title,muted,L"Wallpaper Engine Space");
    RECT strip{Dips(8),page.bottom,all.right-Dips(8),all.bottom};
    if (HasStatus()) TextLine(dc,strip,muted,*site->notice ? site->notice : site->error);
    if (!site || site->error || site->loading) {
        const wchar_t* message=!site ? L"无法启动浏览器，请刷新重试。" :
            site->error ? site->error : L"正在连接 Wallpaper Engine Space…";
        TextLine(dc,page,ink,message);
        if (site && site->error) {
            OffsetRect(&page,0,Dips(34));
            TextLine(dc,page,muted,L"可返回在线库搜索 MP4，或用浏览器打开原页，保存作者提供的视频后导入。");
        }
    }
    EndPaint(w,&ps);
}
LRESULT CALLBACK SpaceProc(HWND w,UINT msg,WPARAM a,LPARAM b) {
    switch (msg) {
    case WM_CREATE:
        for (int i=Leave;i<=Save;++i) {
            if (!CreateWindowExW(0,L"BUTTON",actions[i-Leave].caption,
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,w,
                reinterpret_cast<HMENU>(INT_PTR(i)),GetModuleHandleW(nullptr),nullptr)) return -1;
        }
        return 0;
    case WM_SIZE:
    case WM_DPICHANGED_AFTERPARENT:
        PlaceActions();
        if (site) site->Layout();
        return 0;
    case WM_MOVE:
        if (site) site->Layout();
        return 0;
    case WM_COMMAND:
        if (HIWORD(a)==BN_CLICKED) ActionClick(LOWORD(a));
        return 0;
    case WM_DRAWITEM:
        DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(b));
        return TRUE;
    case WM_PAINT: PaintPanel(w); return 0;
    case WM_ERASEBKGND: return 1;
    case follow:
        if (site && site->pending[0]) {
            wchar_t url[2048];
            StringCchCopyW(url,ARRAYSIZE(url),site->pending);
            site->pending[0]=0;
            if (SpaceUrl(url) && site->view) site->view->Navigate(url);
            else if (Workshop(url)) OpenBrowser(url);
        }
        return 0;
    case tabKey:
        if (a<4) SwitchTab(int(a));
        return 0;
    case online::progress:
    case online::finished:
        if (site) site->Notify(msg,static_cast<LONG>(a));
        return 0;
    case WM_DESTROY:
        ReleaseSite();
        if (font) DeleteObject(font);
        font=nullptr;
        toolbarWidth=fontDpi=0;
        panel=nullptr;
        return 0;
    }
    return DefWindowProcW(w,msg,a,b);
}
} // namespace
void VisitSpace(const wchar_t* slug) {
    StringCchCopyW(recent,ARRAYSIZE(recent),home);
    if (!slug || !*slug) return;
    auto n=wcsspn(slug,L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_");
    if (n && n<=220 && !slug[n])
        StringCchPrintfW(recent,ARRAYSIZE(recent),L"%ls/wallpaper/%ls",home,slug);
}
void LayoutSpace(RECT bounds) {
    if (!panel) return;
    SetWindowPos(panel,nullptr,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                 SWP_NOZORDER|SWP_NOACTIVATE);
    if (site) site->Layout();
}
void ShowSpace(HWND owner,RECT bounds) {
    if (!panel) {
        WNDCLASSW wc{};
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpfnWndProc=SpaceProc;
        wc.lpszClassName=spaceClass;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        panel=CreateWindowExW(WS_EX_CONTROLPARENT,spaceClass,L"Wallpaper Engine Space",
            WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,0,0,owner,nullptr,wc.hInstance,nullptr);
        if (!panel) return;
    }
    LayoutSpace(bounds);
    ShowWindow(panel,SW_SHOWNA);
    if (!site) StartSite();
    else site->Layout();
}
void CloseSpace() { if (panel) DestroyWindow(panel); }
bool SpaceDownloading() { return site && site->file; }
#else
bool SpaceDownloading() { return false; }
void VisitSpace(const wchar_t*) {}
void ShowSpace(HWND,RECT) { LeaveSpace(); }
void LayoutSpace(RECT) {}
void CloseSpace() {}
#endif
