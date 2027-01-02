// Hidden dialog. All host calls and login changes are replaced with test doubles.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <windows.h>
static int UpdatePrompt(HWND,const wchar_t*,const wchar_t*,UINT);
static bool ctrlDown,shiftDown;
static SHORT TestKeyState(int key){
    return ((key==VK_CONTROL && ctrlDown) || (key==VK_SHIFT && shiftDown))?SHORT(0x8000):0;
}
#define GetKeyState TestKeyState
#define MessageBoxW UpdatePrompt
#include "../src/ui.cpp"
#undef MessageBoxW
#undef GetKeyState

namespace update {
Status status{State::Idle,true,{}};
bool writable=true;
int checks=0,installs=0;
const Status& Get(){return status;}
bool SetAutomatic(bool enabled){
    if(!writable) return false;
    status.automatic=enabled;
    SyncUpdates();
    return true;
}
void Check(){++checks;status.state=State::Checking;SyncUpdates();}
void Install(){++installs;status.state=State::Downloading;SyncUpdates();}
}
static int promptResult=IDCANCEL,prompts=0;
static bool downloading,collectionVisible;
static int collectionLayouts,closePrompts,collectionCloses;
static int UpdatePrompt(HWND owner,const wchar_t* text,const wchar_t*,UINT flags) {
    if(downloading) {
        assert(owner==dialog && wcsstr(text,L"取消下载") && (flags&MB_DEFMASK)==MB_DEFBUTTON2);
        ++closePrompts;
        return IDCANCEL;
    }
    assert(owner==dialog && wcsstr(text,L"v1.2.3") && wcsstr(text,L"重启"));
    assert((flags&MB_TYPEMASK)==MB_OKCANCEL && (flags&MB_DEFMASK)==MB_DEFBUTTON2);
    ++prompts;
    return promptResult;
}
static int applied=0,closed=0,online=0;
static unsigned expectedMonitor=1;
static bool automatic=false,allowApply=true;
static bool shuffleEnabled=false,onBattery=false,revertible=false;
static unsigned shuffleScreen=1;
static int cancellations=0;
bool DailyEnabled(){return shuffleEnabled;}
unsigned DailyMonitor(){return shuffleScreen;}
bool SetDaily(bool enabled,unsigned monitor){shuffleEnabled=enabled;shuffleScreen=monitor;return true;}
bool PauseOnBattery(){return onBattery;}
bool BatteryBlocked(){return false;}
bool SetBatteryPause(bool enabled){onBattery=enabled;return true;}
bool IsDownloaded(const Source& src){return src.kind==Kind::Video;}
bool ShuffleNow(unsigned monitor){assert(monitor==shuffleScreen);revertible=true;return true;}
bool CanUndoShuffle(unsigned){return revertible;}
bool UndoShuffle(unsigned){revertible=false;return true;}
static Source chosen{Kind::Scene,L":turbulence"};
bool CancelSource(unsigned monitor,const Source& src) {
    assert(monitor==expectedMonitor && action==Action::Cancelling);
    assert(!lstrcmpiW(chosen.path,src.path));
    ++cancellations;
    chosen={};
    return true;
}
bool ApplySource(unsigned m,const wchar_t* path,const Options& o,bool) {
    assert(m==expectedMonitor && o.fps==60 && o.scale==100 && o.inputHz==120);
    assert(action==Action::Applying);
    ++applied;
    return allowApply && !ResolveSource(path,chosen);
}
bool ReadOptions(unsigned,Source& s,Options& o,bool& global) {
    s=chosen;o={};global=false;return true;
}
void SettingsClosed(){++closed;}
static bool paused=false, globalPause=false, inSpace=false;
void ShowOnline(HWND owner, RECT r){assert(owner==dialog && r.top>0 && abs(r.bottom-Scale(totalHeight))<=1);++online;}
void LayoutOnline(RECT){}
void HideOnline(){}
void CloseOnline(){}
HWND OnlineWindow(){return nullptr;}
bool CollectionDownloading(){return downloading;}
void LayoutCollection(RECT r){
    RECT expected=WebBounds();
    assert(collectionVisible && tab==Collection && EqualRect(&r,&expected));
    ++collectionLayouts;
}
void ShowCollection(HWND owner,RECT r){
    assert(owner==dialog && !collectionVisible);
    collectionVisible=true;
    LayoutCollection(r);
}
void HideCollection(){assert(collectionVisible);collectionVisible=false;}
void CloseCollection(){collectionVisible=false;++collectionCloses;}
void ShowSpace(HWND owner,RECT){assert(owner==dialog);inSpace=true;}
void LayoutSpace(RECT){}
void CloseSpace(){inSpace=false;}
void SearchOnline(const wchar_t* query){assert(!wcscmp(query,L"Elaina"));}
bool PlaybackPaused(){return paused;}
void PausePlayback(bool p){paused=p;SyncPlayback();}
void SetGlobalPause(bool p){globalPause=p;}
static bool Shown(int id) {return (GetWindowLongW(Item(id),GWL_STYLE)&WS_VISIBLE)!=0;}
void StopUsing(const wchar_t*) {}
bool StartsAtLogin(){return automatic;}
bool StartAtLogin(bool enabled){automatic=enabled;return true;}

static LPARAM PointAt(int x,int y) {
    return MAKELPARAM(Scale(x),Scale(y));
}
static void Lift(int cell) {
    Send(IDC_CARD+cell,WM_LBUTTONDOWN,MK_LBUTTON,PointAt(50,40));
    const int x=Scale(50),y=Scale(40),threshold=DragThreshold(SM_CXDRAG);
    Send(IDC_CARD+cell,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+threshold-1,y));
    assert(!drag.ghost);
    Send(IDC_CARD+cell,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+threshold,y));
    assert(drag.ghost && GetCapture()==dialog && drag.from==At(cell));
    assert(GetWindow(dialog,GW_CHILD)==drag.ghost);
}
static void Hover(int x,int y) {
    SendMessageW(dialog,WM_MOUSEMOVE,MK_LBUTTON,PointAt(x,y));
}
static void Release(int x,int y) {
    SendMessageW(dialog,WM_LBUTTONUP,0,PointAt(x,y));
    assert(!drag.ghost && GetCapture()!=dialog);
    if(Item(IDC_DRAG)) {
        assert(motion.ticking && motion.landing);
        StopCardMotion();
    }
    assert(!Item(IDC_DRAG));
}

static void Resize(int width,int height) {
    auto rect=OuterSize(width,height,GetDpiForWindow(dialog));
    assert(SetWindowPos(dialog,nullptr,0,0,rect.cx,rect.cy,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER));
    assert(abs(totalWidth-width)<=1 && abs(totalHeight-height)<=1);
    assert(slots>=columns*2 && slots<=Library::limit);
    assert(gridLeft>=22 && gridLeft+(columns-1)*strideX+cardW<=split-22);
    assert(abs((cardW-12)*9-(cardH-45)*16)<=8);
    assert(scrollTop>=0 && scrollTop<=MaxScroll());
    assert(navLeft[Preferences]+navWidth[Preferences]<searchX && searchW>=100);
    wchar_t caption[16];
    GetDlgItemTextW(dialog,IDC_COLLECTION,caption,ARRAYSIZE(caption));
    assert(!wcscmp(caption,totalWidth<870?L"合集":L"壁纸合集"));
    for(int c=0;c<slots;++c) {
        int top=CardTop(c),bottom=top+Scale(cardH);
        bool shown=tab==Local && At(c)>=0 && top<Scale(gridBottom) && bottom>Scale(gridTop);
        assert(Shown(IDC_CARD+c)==shown);
        if(!shown) continue;
        RECT r;
        GetWindowRect(Item(IDC_CARD+c),&r);
        MapWindowPoints(nullptr,dialog,(POINT*)&r,2);
        assert(r.top==std::max(Scale(gridTop),top) && r.bottom==std::min(Scale(gridBottom),bottom));
    }
    RECT client{};
    GetClientRect(dialog,&client);
    for(HWND item=GetWindow(dialog,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT)) {
        if(!(GetWindowLongW(item,GWL_STYLE)&WS_VISIBLE)) continue;
        RECT r{};
        GetWindowRect(item,&r);
        MapWindowPoints(nullptr,dialog,(POINT*)&r,2);
        assert(r.left>=0 && r.top>=0 && r.right<=client.right+1 && r.bottom<=client.bottom+1);
        assert(r.right>r.left && r.bottom>r.top);
    }
}
static void CheckUpdateControls() {
    using namespace update;
    auto expect=[](const wchar_t* label,bool enabled=true) {
        wchar_t actual[32];
        GetDlgItemTextW(dialog,IDC_UPDATE,actual,32);
        assert(!wcscmp(actual,label) && !!IsWindowEnabled(Item(IDC_UPDATE))==enabled);
    };
    assert(Shown(IDC_AUTO_UPDATE) && Shown(IDC_UPDATE) && Checked(IDC_AUTO_UPDATE));
    RECT button,toggle,above;
    GetWindowRect(Item(IDC_UPDATE),&button);
    GetWindowRect(Item(IDC_AUTO_UPDATE),&toggle);
    GetWindowRect(Item(IDC_RESET_SIZE),&above);
    assert(button.right<toggle.left && button.top>above.bottom);
    writable=false;
    Send(IDC_AUTO_UPDATE,BM_CLICK);
    assert(Checked(IDC_AUTO_UPDATE) && *notice);
    writable=true;
    Send(IDC_AUTO_UPDATE,BM_CLICK);
    assert(!status.automatic && !Checked(IDC_AUTO_UPDATE) && !*notice);
    expect(L"检查更新");
    Send(IDC_UPDATE,BM_CLICK);
    assert(checks==1 && !installs && !prompts);
    expect(L"正在检查…",false);
    status.state=State::Failed;
    SyncUpdates();
    expect(L"重新检查");
    Send(IDC_UPDATE,BM_CLICK);
    assert(checks==2);
    status={State::Available,false,L"1.2.3"};
    SyncUpdates();
    assert(HasUpdate() && !installs && !prompts);
    expect(L"立即更新");
    Send(IDC_UPDATE,BM_CLICK);
    assert(!installs && prompts==1);
    promptResult=IDOK;
    Send(IDC_UPDATE,BM_CLICK);
    expect(L"正在下载…",false);
    assert(installs==1 && prompts==2);
    status.state=State::InstallFailed;
    SyncUpdates();
    expect(L"重试更新");
    Send(IDC_UPDATE,BM_CLICK);
    assert(installs==2 && prompts==3);
    status.state=State::Current;
    SyncUpdates();
    assert(!HasUpdate() && !Checked(IDC_AUTO_UPDATE));
    expect(L"检查更新");
}
// Exercise the real HWND repaint order without showing or activating a window.
// Sample the surface immediately, before a pending WM_PAINT could hide a flash.
static void CheckScrollFrames() {
    Resize(defaultWidth,defaultHeight);
    Rebuild(0);
    auto style=GetWindowLongPtrW(dialog,GWL_EXSTYLE);
    SetWindowLongPtrW(dialog,GWL_EXSTYLE,(style & ~WS_EX_APPWINDOW) | WS_EX_LAYERED |
                      WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
    assert(SetLayeredWindowAttributes(dialog,0,0,LWA_ALPHA));
    ShowWindow(dialog,SW_SHOWNOACTIVATE);
    ClearCovers();
    auto color=[](int n,int half) {return RGB(32+n%191,half?180:75,117);};
    int step=RowStep();
    HBITMAP strip=nullptr;
    bool clippedTop=false,clippedBottom=false;
    for(int offset:{step/3,step/2,step+step/3,step*8,step/3,0}) {
        int first=offset/step*columns;
        HDC dc=GetDC(dialog),tile=CreateCompatibleDC(dc);
        for(int i=first;i<std::min(first+slots,filtered);++i) {
            auto& cover=thumbs[order[i]];
            if(cover.image) continue;
            cover.loaded=true;
            cover.image=CreateCompatibleBitmap(dc,160,90);
            assert(cover.image);
            auto old=SelectObject(tile,cover.image);
            Fill(tile,{0,0,160,45},color(i,0));
            Fill(tile,{0,45,160,90},color(i,1));
            SelectObject(tile,old);
        }
        DeleteDC(tile);
        ReleaseDC(dialog,dc);
        ScrollTo(offset);
        assert(motion.scrolling && motion.frame && (!strip || strip==motion.frame));
        strip=motion.frame;
        dc=GetDCEx(dialog,nullptr,DCX_CACHE);
        assert(dc);
        for(int c=0;c<slots && first+c<filtered;++c) {
            int x=Scale(gridLeft+c%columns*strideX+cardW/3);
            int y=Scale(gridTop)+(first+c)/columns*step-offset;
            for(int half:{0,1}) {
                int sample=y+Scale(6+(cardH-45)*(1+2*half)/4);
                if(sample<Scale(gridTop) || sample>=Scale(gridBottom)) continue;
                clippedTop|=y<Scale(gridTop);
                clippedBottom|=y+Scale(cardH)>Scale(gridBottom);
                assert(GetPixel(dc,x,sample)==color(first+c,half));
            }
        }
        ReleaseDC(dialog,dc);
    }
    assert(clippedTop && clippedBottom);
    SendMessageW(motion.layer,WM_TIMER,1,0);
    assert(!motion.scrolling && !motion.frame && !motion.layer && !motion.buffer);
    auto dc=GetDCEx(dialog,nullptr,DCX_CACHE);
    assert(dc && GetPixel(dc,Scale(gridLeft+cardW/3),Scale(gridTop+20))==color(0,0));
    ReleaseDC(dialog,dc);
    ShowWindow(dialog,SW_HIDE);
}
static void CheckCollection(const wchar_t* base) {
    auto shortcut=[](WPARAM key,PageId page,bool shift=false) {
        MSG msg{};
        msg.hwnd=Item(navIds[tab]);msg.message=WM_KEYDOWN;msg.wParam=key;
        ctrlDown=true;shiftDown=shift;
        assert(FilterSettings(&msg) && tab==page && collectionVisible==(page==Collection));
        ctrlDown=shiftDown=false;
    };
    Send(IDC_COLLECTION,BM_CLICK);
    assert(collectionVisible && tab==Collection && !Shown(IDC_SEARCH) && !Shown(IDC_CARD));
    int layouts=collectionLayouts;
    Resize(minWidth,minHeight);
    Resize(defaultWidth,defaultHeight);
    assert(collectionLayouts>layouts);
    shortcut('4',Preferences);
    Send(IDC_BACK,BM_CLICK);
    assert(tab==Collection && collectionVisible);
    shortcut('1',Local);
    shortcut(VK_TAB,Preferences,true);
    shortcut(VK_TAB,Local);
    shortcut('2',Online);
    shortcut('3',Collection);
    downloading=true;
    SendMessageW(dialog,WM_CLOSE,0,0);
    assert(closePrompts==1 && SettingsOpen());
    downloading=false;
    SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    assert(tab==Local && !collectionVisible);

    wchar_t file[MAX_PATH];
    assert(SUCCEEDED(StringCchPrintfW(file,MAX_PATH,L"%ls.hlsl",base)));
    HANDLE out=CreateFileW(file,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(out!=INVALID_HANDLE_VALUE);
    DWORD bytes;
    assert(WriteFile(out,"void main(){}",13,&bytes,nullptr) && bytes==13);
    CloseHandle(out);
    int count=lib->count,before=applied;
    SetDlgItemTextW(dialog,IDC_SEARCH,L"周期表");
    int previous=selected;
    assert(ImportCollection(file,false) && tab==Local && selected==previous && filtered==1);
    assert(lib->count==count+1 && lib->Find(file)>=0 && applied==before);
    SwitchTab(Collection);
    assert(!ImportCollection(base,false));
    assert(ImportCollection(file,false) && selected==lib->Find(file) && applied==before);
    expectedMonitor=MonitorChoice();
    allowApply=true;
    assert(ImportCollection(file,true) && applied==before+1 && chosen.kind==Kind::Scene);
    assert(lib->count==count+1 && tab==Collection && action==Action::Applied);
    assert(DeleteFileW(file));
    ReturnToLibrary();
    // The catalogue keeps disconnected assets. UI options should still
    // reflect the file type, even without a renderer or a thumbnail.
    Source points{Kind::Scene};
    assert(SUCCEEDED(StringCchPrintfW(points.path,ARRAYSIZE(points.path),L"%ls.wwp",base)));
    int index=lib->Add(points);
    assert(index>=0);
    Rebuild(index);
    assert(IsWindowEnabled(Item(IDC_FPS)) && IsWindowEnabled(Item(IDC_SCALE)));
    assert(!IsWindowEnabled(Item(IDC_INPUT)) && !IsWindowEnabled(Item(IDC_AUDIO)));
    Select(lib->Find(file));
    assert(IsWindowEnabled(Item(IDC_INPUT)) && IsWindowEnabled(Item(IDC_AUDIO)));
}
int main() {
    assert(SUCCEEDED(CoInitialize(nullptr)));
    wchar_t title[260];
    Title(Source{Kind::Video,L"Snow · 1a315dde.mp4"},title);
    assert(!wcscmp(title,L"Snow"));
    wchar_t dir[MAX_PATH],file[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,dir));
    assert(GetTempFileNameW(dir,L"WLG",0,file));
    assert(DeleteFileW(file));
    assert(OpenLibrary(nullptr,file));
    assert(!IsWindowVisible(dialog));
    assert(Shown(IDC_LOCAL) && Shown(IDC_ONLINE) && Shown(IDC_COLLECTION) && Shown(IDC_PREFERENCES));
    assert(!Shown(IDC_STARTUP) && !Shown(IDC_GLOBAL) && !Shown(IDC_AUDIO) && !Shown(IDC_FPS));
    assert(!Item(IDC_PLAY_PAUSE) && !Shown(IDC_DAILY) && !Shown(IDC_BATTERY));
    assert(!Shown(IDC_AUTO_UPDATE) && !Shown(IDC_UPDATE));
    assert(GetWindowLongW(dialog,GWL_STYLE)&WS_THICKFRAME);
    assert(GetWindowLongW(dialog,GWL_STYLE)&WS_MAXIMIZEBOX);
    assert(action==Action::Applied);
    MINMAXINFO limits{};
    SendMessageW(dialog,WM_GETMINMAXINFO,0,LPARAM(&limits));
    assert(limits.ptMinTrackSize.x==OuterSize(minWidth,minHeight,GetDpiForWindow(dialog)).cx);
    Resize(minWidth,minHeight);
    assert(!Item(220) && !Item(221)); // no paging controls
    assert(columns==2 && MaxScroll()>0);
    Resize(1250,720);
    assert(columns>=4 && selected==1 && action==Action::Applied);
    Resize(defaultWidth,defaultHeight);
    Send(IDOK,BM_CLICK);
    assert(cancellations==1 && action==Action::Ready && !*current);
    assert(selected==1 && lib->count==7);
    assert(MonitorChoice()==1 && Send(IDC_SORT,CB_GETCURSEL)==0);
    Send(IDC_CARD+2,BM_CLICK);
    assert(selected==2 && !applied);
    Send(IDOK,BM_CLICK);
    assert(action==Action::Applied);
    GetDlgItemTextW(dialog,IDOK,title,260);
    assert(wcsstr(title,L"已应用"));
    assert(applied==1 && SettingsOpen() && chosen.kind==Kind::Elements);
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDC_CARD,BN_DBLCLK),LPARAM(Item(IDC_CARD)));
    assert(applied==2 && SettingsOpen() && chosen.kind==Kind::Pendulum);
    Send(IDC_ONLINE,BM_CLICK);
    assert(online==1 && SettingsOpen() && tab==Online && !Shown(IDC_CARD));
    Resize(818,542);
    assert(online==1 && tab==Online && !Shown(IDC_CARD));
    OpenSpace();
    assert(inSpace && viewingSpace);
    Resize(defaultWidth,defaultHeight);
    assert(online==1 && inSpace);
    LeaveSpace(L"Elaina");
    assert(!inSpace && !viewingSpace && tab==Online);
    Send(IDC_PREFERENCES,BM_CLICK);
    assert(tab==Preferences && Shown(IDC_STARTUP) && !Shown(IDC_SEARCH));
    Send(IDC_BACK,BM_CLICK);
    assert(tab==Online && !Shown(IDC_STARTUP));
    ReturnToLibrary();
    assert(tab==Local && Shown(IDC_CARD) && selected==0);
    Lift(0);
    Hover(277,105);
    assert(drag.to==1 && PreviewIndex(0)==1 && PreviewIndex(1)==-1);
    assert(lib->Find(L":pendulum")==0);
    MSG esc{};
    esc.hwnd=dialog;esc.message=WM_KEYDOWN;esc.wParam=VK_ESCAPE;
    assert(FilterSettings(&esc));
    assert(!drag.ghost && SettingsOpen() && selected==0 && lib->Find(L":pendulum")==0);
    Lift(0);
    Hover(277,105);
    SendMessageW(dialog,WM_MOUSEMOVE,0,PointAt(277,105));
    assert(!drag.ghost && selected==0);
    Lift(0);
    SendMessageW(dialog,WM_RBUTTONDOWN,MK_RBUTTON|MK_LBUTTON,PointAt(277,105));
    assert(!drag.ghost && selected==0);
    Lift(0);
    RECT bounds;
    GetWindowRect(dialog,&bounds);
    SendMessageW(dialog,WM_DPICHANGED,MAKELONG(96,96),LPARAM(&bounds));
    assert(!drag.ghost && selected==0 && dpi<=96);
    normalBounds={};
    Layout(96);
    assert(!MaxScroll() && columns==3);
    Lift(0);
    Hover(277,105);
    Release(710,129); // mouse-up outside the grid cancels, even after a valid target
    assert(lib->Find(L":pendulum")==0);
    Lift(0);
    Hover(277,105);
    Release(277,105);
    assert(selected==1 && lib->Find(L":pendulum")==1);
    assert(applied==2);
    Send(IDC_REMOVE,BM_CLICK);
    assert(lib->Find(L":pendulum")==-1);
    Send(IDC_UNDO,BM_CLICK);
    assert(lib->Find(L":pendulum")==1);
    SetDlgItemTextW(dialog,IDC_SEARCH,L"周期表");
    assert(filtered==1 && selected==2 && !CanMove());
    Send(IDC_CARD,WM_LBUTTONDOWN,MK_LBUTTON,PointAt(50,40));
    assert(drag.pressed<0);
    Send(IDC_CARD,WM_LBUTTONUP,0,PointAt(50,40));
    ClearSearch();Rebuild(0);
    for(int i=0;i<4;++i) {
        Source extra{Kind::Image};
        StringCchPrintfW(extra.path,ARRAYSIZE(extra.path),L"%ls%d.jpg",file,i);
        assert(lib->Add(extra)==7+i);
    }
    Rebuild(10);
    Resize(minWidth,minHeight);
    assert(scrollTop==MaxScroll() && Shown(IDC_CARD+10-First()));
    Lift(10-First());
    Resize(1212,724);
    assert(!drag.ghost && selected==10 && GetCapture()!=dialog);
    Resize(defaultWidth,defaultHeight);
    Rebuild(1);
    // Scrolling clips buttons under the fixed toolbar and footer. Browsing
    // never changes the detail panel, selection or applied wallpaper.
    assert(scrollTop==0 && MaxScroll()>0);
    ScrollTo(Scale(47));
    assert(selected==1 && First()==0 && Cropped(0)>0 && Shown(IDC_CARD+9));
    Resize(defaultWidth,defaultHeight);
    assert(scrollTop==Scale(47));
    auto thumb=ScrollThumb();
    int barX=Scale(split-8);
    SendMessageW(dialog,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(barX,thumb.top+2));
    assert(GetCapture()==dialog && barGrab==2);
    SendMessageW(dialog,WM_LBUTTONUP,0,MAKELPARAM(barX,Scale(gridBottom)));
    assert(GetCapture()!=dialog && barGrab==-1 && scrollTop==MaxScroll() && selected==1);
    MSG key{};
    key.message=WM_KEYDOWN;
    key.hwnd=Item(IDC_CARD+10-First());
    key.wParam=VK_HOME;
    assert(FilterSettings(&key) && selected==0 && scrollTop==0);
    key.hwnd=Item(IDC_CARD);
    key.wParam=VK_END;
    assert(FilterSettings(&key) && selected==10 && scrollTop==MaxScroll());
    Select(1);
    assert(!scrollTop);
    Lift(1);
    Hover(455,gridBottom-10);
    assert(drag.edge==1);
    SendMessageW(dialog,WM_TIMER,edgeTimer,0);
    assert(scrollTop>0 && scrollTop<MaxScroll());
    for(int i=0;i<100 && drag.edge;++i) SendMessageW(dialog,WM_TIMER,edgeTimer,0);
    assert(scrollTop==MaxScroll() && drag.to==10 && !drag.edge);
    assert(PreviewIndex(9-First())==10 && PreviewIndex(10-First())==-1);
    Release(455,gridBottom-10); // empty final slot appends
    assert(selected==10 && scrollTop==MaxScroll() && lib->Find(L":pendulum")==10);
    Lift(10-First());
    PositionDrag(drag.pointer,-MaxScroll());
    Hover(277,105);
    assert(!scrollTop && PreviewIndex(2)==1);
    Release(277,105);
    assert(selected==1 && !scrollTop && lib->Find(L":pendulum")==1);
    Lift(0);
    PositionDrag(drag.pointer,MaxScroll());
    ReleaseCapture();
    assert(!drag.ghost && selected==1 && !scrollTop);
    Send(IDC_SORT,CB_SETCURSEL,1);
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDC_SORT,CBN_SELCHANGE),LPARAM(Item(IDC_SORT)));
    assert(!CanMove() && lib->sort==1 && !*notice);
    // A locally downloaded MP4 goes through ResolveSource and the same apply path.
    wchar_t media[MAX_PATH];
    assert(SUCCEEDED(StringCchPrintfW(media,MAX_PATH,L"%ls.mp4",file)));
    HANDLE stream=CreateFileW(media,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(stream!=INVALID_HANDLE_VALUE);
    DWORD written;
    assert(WriteFile(stream,"0000ftypisom",12,&written,nullptr) && written==12);
    CloseHandle(stream);
    SetDlgItemTextW(dialog,IDC_SEARCH,L"周期表");
    expectedMonitor=0;
    Send(IDC_MONITOR,CB_SETCURSEL,0);
    assert(ImportOnline(media));
    assert(filtered==12 && selected==lib->Find(media) && chosen.kind==Kind::Video);
    assert(ImportOnline(media) && lib->count==12 && applied==4 && SettingsOpen());
    allowApply=false;
    assert(!ImportOnline(media) && lib->count==12 && applied==5);
    assert(action==Action::Failed);
    Send(IDC_PREFERENCES,BM_CLICK);
    assert(Shown(IDC_DAILY) && Shown(IDC_BATTERY) && Shown(IDC_REMEMBER));
    Send(IDC_DAILY,BM_CLICK);
    assert(shuffleEnabled && shuffleScreen==0 && !automatic);
    assert(!IsWindowEnabled(Item(IDC_SHUFFLE)));
    Send(IDC_BATTERY,BM_CLICK);
    assert(onBattery);
    Resize(750,500);
    assert(tab==Preferences && selected==lib->Find(media) && Checked(IDC_BATTERY));
    CheckUpdateControls();
    Send(IDC_RESET_SIZE,BM_CLICK);
    assert(totalWidth==defaultWidth && totalHeight==defaultHeight && columns==3);
    Send(IDC_REMEMBER,BM_CLICK);
    assert(!rememberSize);
    Send(IDC_STARTUP,BM_CLICK);
    assert(automatic && Shown(IDC_REVERT_START));
    Send(IDC_REVERT_START,BM_CLICK);
    assert(!automatic && !Shown(IDC_REVERT_START));
    Send(IDC_GLOBAL,BM_CLICK);
    assert(globalPause);
    Send(IDC_DEFAULTS,BM_CLICK);
    assert(Checked(IDC_GLOBAL));
    Select(lib->Find(L":turbulence"));
    SetDlgItemTextW(dialog,IDC_FPS,L"72");
    Resize(820,525);
    assert(GetDlgItemInt(dialog,IDC_FPS,nullptr,FALSE)==72 && Checked(IDC_GLOBAL));
    chosen=lib->items[selected];
    LoadDisplay();
    assert(IsWindowEnabled(Item(IDC_SHUFFLE)));
    Send(IDC_SHUFFLE,BM_CLICK);
    assert(revertible && IsWindowEnabled(Item(IDC_PREVIOUS)));
    Send(IDC_PREVIOUS,BM_CLICK);
    assert(!revertible && !IsWindowEnabled(Item(IDC_PREVIOUS)));
    SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    assert(SettingsOpen() && tab==Local && !Shown(IDC_STARTUP));
    SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    assert(!SettingsOpen() && closed==1);
    SyncUpdates();
    assert(OpenLibrary(nullptr,file));
    assert(!Checked(IDC_AUTO_UPDATE));
    assert(lib->Find(L":pendulum")==1 && lib->sort==1 && lib->Find(media)>=0);
    CheckCollection(file);
    // Stress the full library without writing it to the user's catalogue.
    lib->sort=0;
    for(int i=lib->count;i<Library::limit;++i) {
        Source extra{Kind::Image};
        StringCchPrintfW(extra.path,ARRAYSIZE(extra.path),L"%ls-library-%d.jpg",file,i);
        assert(lib->Add(extra)==i);
    }
    Rebuild(0);
    UINT lines=3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    Send(IDC_CARD,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA/2),0);
    if(lines) assert(scrollTop>0 && scrollTop<ViewHeight());
    int partial=scrollTop;
    POINT middle{Scale(100),Scale(150)};
    ClientToScreen(dialog,&middle);
    MSG wheel{};
    wheel.hwnd=Item(IDC_SORT);
    wheel.message=WM_MOUSEWHEEL;
    wheel.wParam=MAKEWPARAM(0,-WHEEL_DELTA);
    wheel.lParam=MAKELPARAM(middle.x,middle.y);
    assert(FilterSettings(&wheel) && !lib->sort);
    if(lines) assert(scrollTop>partial);
    assert(scrollTop<MaxScroll() && selected==0);
    // Recycled slots keep the visible covers and the offscreen selection.
    for(auto& t:thumbs) t.loaded=true;
    ScrollTo(MaxScroll());
    assert(First()>0 && At(Library::limit-1-First())==Library::limit-1);
    for(int i=0;i<Library::limit;++i) assert(thumbs[i].loaded==(i==0 || i>=First()));
    assert(selected==0 && !Shown(IDC_CARD+Library::limit-First()));
    CheckScrollFrames();
    SetDlgItemTextW(dialog,IDC_SEARCH,L"周期表");
    assert(!scrollTop && !MaxScroll() && filtered==1 && Shown(IDC_CARD));
    CloseSettings();
    assert(!collectionVisible && collectionCloses==2 && !ImportCollection(media,false));
    assert(!ImportOnline(media));
    assert(DeleteFileW(media));
    assert(DeleteFileW(file));
    CoUninitialize();
    return 0;
}
