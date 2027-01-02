// Exercise the real child window and worker queue without a network, files
// or a live desktop. Only the transport, installed state and import are fake.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../src/collection.cpp"

namespace {
std::atomic<bool> offline{true},hold{false},broken{false};
std::atomic<unsigned> installedMask{0};
std::atomic<int> cancelled{0};
DWORD uiThread;
int imports,applications;
bool allowImport=true,closeOnImport=false;
wchar_t imported[1024]{};

void Path(const collection::Item& item,wchar_t (&dest)[1024]) {
    StringCchPrintfW(dest,ARRAYSIZE(dest),L"C:\\Test\\%ls.wwp",item.id);
}

template<class Condition> void Until(Condition ready) {
    auto deadline=GetTickCount64()+8000;
    while(!ready()) {
        assert(GetTickCount64()<deadline);
        MsgWaitForMultipleObjectsEx(0,nullptr,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        MSG msg;
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}
void Idle() {
    Until([] {
        if(panel->list || CollectionDownloading()) return false;
        for(auto& tile:panel->tiles) if(tile.pending) return false;
        return true;
    });
}
HWND Button(int id) {
    auto button=GetDlgItem(panel->window,id);
    assert(button);
    return button;
}
bool Shown(int id) { return (GetWindowLongW(Button(id),GWL_STYLE)&WS_VISIBLE)!=0; }
void Click(int id) {
    assert(Shown(id) && IsWindowEnabled(Button(id)));
    SendMessageW(Button(id),BM_CLICK,0,0);
}
void Caption(int id,const wchar_t* expected) {
    wchar_t actual[64]{};
    GetWindowTextW(Button(id),actual,ARRAYSIZE(actual));
    assert(!wcscmp(actual,expected));
}
void CheckLayout(int width,int height) {
    RECT bounds{0,panel->S(65),panel->S(width),panel->S(height)};
    LayoutCollection(bounds);
    RECT client{};
    GetClientRect(panel->window,&client);
    assert(client.right==bounds.right && client.bottom==bounds.bottom-bounds.top);
    for(HWND child=GetWindow(panel->window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
        if(!(GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE)) continue;
        RECT r;
        GetWindowRect(child,&r);
        MapWindowPoints(nullptr,panel->window,reinterpret_cast<POINT*>(&r),2);
        assert(!IsRectEmpty(&r) && r.left>=0 && r.top>=0 && r.right<=client.right && r.bottom<=client.bottom);
    }
    auto dc=CreateCompatibleDC(nullptr);
    auto bitmap=CreateBitmap(client.right,client.bottom,1,32,nullptr);
    assert(dc && bitmap);
    auto old=SelectObject(dc,bitmap);
    SendMessageW(panel->window,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT);
    assert(GetPixel(dc,0,0)==paper);
    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
}

namespace collection {
const wchar_t* FetchCatalog(Catalog& out,volatile LONG*) {
    assert(GetCurrentThreadId()!=uiThread);
    if(offline) return L"offline";
    out.count=5;
    for(int i=0;i<out.count;++i) {
        auto& item=out.items[i];
        item.id[0]=wchar_t(L'a'+i);
        StringCchPrintfW(item.title,ARRAYSIZE(item.title),L"示例 %d",i);
        item.size=2048;
    }
    return nullptr;
}
const wchar_t* FetchCover(const Item& item,Cover& cover,volatile LONG*) {
    if(item.id[0]==L'e') return L"missing image";
    // A 1x1 BMP drives WIC and the GDI painting path entirely in memory.
    constexpr DWORD offset=sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER);
    BITMAPFILEHEADER header{0x4d42,offset+4,0,0,offset};
    BITMAPINFOHEADER info{sizeof(info),1,1,1,24,BI_RGB,4,0,0,0,0};
    cover.size=header.bfSize;
    cover.bytes.reset(new BYTE[cover.size]{});
    memcpy(cover.bytes.get(),&header,sizeof(header));
    memcpy(cover.bytes.get()+sizeof(header),&info,sizeof(info));
    return nullptr;
}
bool Installed(const Item& item,wchar_t (&path)[1024],volatile LONG*) {
    if(!(installedMask.load()&(1u<<(item.id[0]-L'a')))) return false;
    Path(item,path);
    return true;
}
const wchar_t* Download(const Item& item,wchar_t (&path)[1024],const Cover*,
                        volatile LONG* cancel,volatile LONG* received) {
    assert(GetCurrentThreadId()!=uiThread);
    InterlockedExchange(received,item.size/2);
    while(hold && !InterlockedCompareExchange(cancel,0,0)) Sleep(1);
    if(InterlockedCompareExchange(cancel,0,0)) { ++cancelled; return L"cancelled"; }
    if(broken) return L"incomplete";
    installedMask.fetch_or(1u<<(item.id[0]-L'a'));
    Path(item,path);
    return nullptr;
}
}

bool ImportCollection(const wchar_t* file,bool apply) {
    assert(GetCurrentThreadId()==uiThread);
    ++imports;
    if(apply) ++applications;
    StringCchCopyW(imported,ARRAYSIZE(imported),file);
    if(closeOnImport) CloseCollection();
    return allowImport;
}

int main() {
    uiThread=GetCurrentThreadId();
    assert(SUCCEEDED(RoInitialize(RO_INIT_SINGLETHREADED)));
    HWND owner=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1024,768,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(owner && !IsWindowVisible(owner));
    RECT bounds{0,65,1008,628};
    ShowCollection(owner,bounds);
    assert(panel && panel->visible && GetParent(panel->window)==owner && !IsWindowVisible(panel->window));
    Idle();
    assert(panel->warning && !panel->Count() && !Shown(first));
    offline=false;
    Click(refresh);
    Idle();
    assert(panel->Count()==5 && panel->Shown()==3 && !panel->warning);
    assert(!IsWindowEnabled(Button(previous)) && panel->tiles[0].bmp);
    CheckLayout(750,500);
    CheckLayout(1800,800);
    Click(next);
    Idle();
    assert(panel->page==1 && panel->Shown()==2 && !Shown(first+2) && !IsWindowEnabled(Button(next)));
    assert(panel->tiles[0].bmp && !panel->tiles[1].bmp);
    Caption(first,L"下载到本地");
    hold=true;
    Click(first);
    Until([]{return panel->percent==50;});
    assert(CollectionDownloading() && !IsWindowEnabled(Button(previous)) && !IsWindowEnabled(Button(refresh)));
    Caption(first,L"取消下载");
    HideCollection();
    assert(!panel->visible && !panel->tiles[0].bmp && CollectionDownloading());
    hold=false;
    Idle();
    assert(imports==1 && !applications && !wcscmp(imported,L"C:\\Test\\d.wwp"));
    ShowCollection(owner,bounds);
    Idle();
    assert(panel->page==1);
    Caption(first,L"应用壁纸");
    Click(first);
    Idle();
    assert(imports==2 && applications==1 && !panel->warning);
    allowImport=false;
    Click(first);
    Idle();
    assert(panel->warning && applications==2);
    allowImport=true;
    // Cancel after the worker returned success but before its UI timer
    // collects the result. Do not pump messages until cancellation.
    Click(first);
    auto deadline=GetTickCount64()+8000;
    while(!Done(panel->download)) {
        assert(GetTickCount64()<deadline);
        Sleep(1);
    }
    Click(first);
    Idle();
    assert(!panel->warning && imports==3 && applications==2);
    Caption(first,L"应用壁纸");
    Click(previous);
    Idle();
    assert(panel->page==0);
    broken=true;
    Click(first);
    Idle();
    assert(panel->warning && imports==3);
    broken=false;
    hold=true;
    Click(first);
    Until([]{return panel->percent==50;});
    Click(first);
    Idle();
    assert(cancelled==1 && !panel->warning && imports==3 && !panel->tiles[0].installed);
    Caption(first,L"下载到本地");

    // The worker may finish after the user has reopened the library.
    Click(first);
    Until([]{return panel->percent==50;});
    CloseCollection();
    assert(!panel && !CollectionDownloading());
    ShowCollection(owner,bounds);
    Until([]{return cancelled==2;});
    Idle();
    assert(imports==3 && panel->page==0 && !panel->tiles[0].installed);
    // A nested host message loop can close the panel during Apply.
    hold=false;
    Click(next);
    Idle();
    Caption(first,L"应用壁纸");
    closeOnImport=true;
    Click(first);
    Until([]{return !panel;});
    assert(applications==3 && !CollectionDownloading());
    DestroyWindow(owner);
    RoUninitialize();
    puts("Collection: offline retry, layout, pages, downloads, apply, cancellation and reopen passed.");
}
