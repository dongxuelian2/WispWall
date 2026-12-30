#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/space.cpp"
#include <cassert>
#include <cstdio>
#include <cstring>

void LeaveSpace(const wchar_t*) {}
void SwitchTab(int) {}
void RememberSpace(const wchar_t*) {}
bool ImportOnline(const wchar_t*) { assert(false); return false; }

#ifdef WISPWALL_WEB
namespace {
constexpr wchar_t detail[]=L"https://www.wallpaperengine.space/zh-cn/wallpaper/elaina-window-day-night-wandering-witch";
constexpr wchar_t movie[]=L"https://media.wallpaperengine.space/wallpapers/v1/elaina-window-day-night-wandering-witch.mp4";
void CheckAddresses() {
    VisitSpace(L"elaina-window-day-night-wandering-witch");
    assert(!wcscmp(recent,detail));
    VisitSpace(L"../other/?file=1");
    assert(!wcscmp(recent,home));
    VisitSpace(nullptr);
    assert(!wcscmp(recent,home));
    assert(SpaceUrl(detail) && SpaceUrl(home));
    assert(!SpaceUrl(L"https://www.wallpaperengine.space.example.com/"));
    assert(!SpaceUrl(L"https://www.wallpaperengine.space@other.test/"));
    assert(!SpaceUrl(L"file:///C:/windows"));
    assert(!SpaceUrl(L"https://www.wallpaperengine.space/\"test"));
    assert(Workshop(L"https://steamcommunity.com/sharedfiles/filedetails/?id=123"));
    assert(!Workshop(L"steam://run/123"));
    assert(!Workshop(L"https://steamcommunity.com.evil.test/workshop/"));
    wchar_t words[81];
    assert(SearchWords(detail,words) && !wcscmp(words,L"Elaina"));
    assert(SearchWords(L"https://wallpaperengine.space/wallpaper/falling-snow?sort=1",words) &&
           !wcscmp(words,L"falling snow"));
    assert(!SearchWords(L"https://wallpaperengine.space/?next=/wallpaper/snow",words));
    assert(!SearchWords(home,words));
    assert(SamePreview(detail,movie));
    assert(!SamePreview(home,movie));
    assert(!SamePreview(L"https://www.wallpaperengine.space/zh-cn/wallpaper/another",movie));
    assert(!SamePreview(detail,L"https://media.wallpaperengine.space/wallpapers/v1/other.mp4"));
    assert(!SamePreview(detail,L"https://media.wallpaperengine.space/wallpapers/v1/elaina-window-day-night-wandering-witch.mp4?t=token"));
    assert(!SamePreview(detail,L"https://media.wallpaperengine.space/wallpapers/../elaina-window-day-night-wandering-witch.mp4"));
    assert(!SamePreview(detail,L"https://media.wallpaperengine.space.example.org/wallpapers/v1/elaina-window-day-night-wandering-witch.mp4"));
}
void Probe(bool openDetail) {
    HWND w=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,
                          -32000,-32000,1008,591,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(w);
    ShowWindow(w,SW_SHOWNOACTIVATE);
    if (openDetail) StringCchCopyW(recent,ARRAYSIZE(recent),detail);
    ShowSpace(w,{0,0,1008,591});
    assert(site && panel && !IsWindowEnabled(GetDlgItem(panel,Save)));
    MSG m{};
    auto start=GetTickCount64();
    while (site && GetTickCount64()-start<20000) {
        if (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        } else Sleep(5);
        if (!site->loading && (site->CanSave() || (!site->error && !openDetail))) break;
    }
    assert(site && site->view);
    wchar_t* title=nullptr;
    site->view->get_DocumentTitle(&title);
    char utf8[1024]{};
    if (title) WideCharToMultiByte(CP_UTF8,0,title,-1,utf8,sizeof(utf8),nullptr,nullptr);
    printf("WebView2 status=%d loading=%d failed=%d preview=%d title=%s\n",
           site->status,site->loading,site->error!=nullptr,site->CanSave(),utf8);
    CoTaskMemFree(title);
    ComPtr<ICoreWebView2Settings> settings;
    assert(SUCCEEDED(site->view->get_Settings(&settings)));
    BOOL enabled=TRUE;
    assert(SUCCEEDED(settings->get_AreHostObjectsAllowed(&enabled)) && !enabled);
    assert(SUCCEEDED(settings->get_IsWebMessageEnabled(&enabled)) && !enabled);
    assert(IsWindowEnabled(GetDlgItem(panel,Match)));
    assert(!!IsWindowEnabled(GetDlgItem(panel,Save))==site->CanSave());
    settings.Reset();
    CloseSpace();
    assert(!site && !panel);
    DestroyWindow(w);
}
}
#endif
int main(int argc,char** argv) {
#ifdef WISPWALL_WEB
    CheckAddresses();
    if (argc>1) {
        CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        Probe(!strcmp(argv[1],"--detail"));
        CoUninitialize();
    }
    puts("Space address and preview tests passed.");
#else
    (void)argc; (void)argv;
#endif
}
