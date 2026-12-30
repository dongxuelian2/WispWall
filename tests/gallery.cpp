// Hidden dialog. All host calls and login changes are replaced with test doubles.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include "../src/ui.cpp"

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
    assert(columns*rows==pageSize && pageSize<=maxCards);
    assert(gridLeft>=22 && gridLeft+(columns-1)*strideX+cardW<=split-22);
    assert(gridTop+(rows-1)*strideY+cardH<=gridBottom);
    assert(abs((cardW-12)*9-(cardH-45)*16)<=8);
    assert(page==Pos(selected)/pageSize);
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
    assert(Shown(IDC_LOCAL) && Shown(IDC_ONLINE) && Shown(IDC_PREFERENCES));
    assert(!Shown(IDC_STARTUP) && !Shown(IDC_GLOBAL) && !Shown(IDC_AUDIO) && !Shown(IDC_FPS));
    assert(!Item(IDC_PLAY_PAUSE) && !Shown(IDC_DAILY) && !Shown(IDC_BATTERY));
    assert(GetWindowLongW(dialog,GWL_STYLE)&WS_THICKFRAME);
    assert(GetWindowLongW(dialog,GWL_STYLE)&WS_MAXIMIZEBOX);
    assert(action==Action::Applied);
    MINMAXINFO limits{};
    SendMessageW(dialog,WM_GETMINMAXINFO,0,LPARAM(&limits));
    assert(limits.ptMinTrackSize.x==OuterSize(minWidth,minHeight,GetDpiForWindow(dialog)).cx);
    Resize(minWidth,minHeight);
    assert(pageSize==4 && !Shown(IDC_CARD+4));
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
    assert(pageSize==9 && columns==3);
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
    assert(page==2 && At(2)==10);
    Lift(2);
    Resize(1212,724);
    assert(!drag.ghost && selected==10 && GetCapture()!=dialog);
    Resize(defaultWidth,defaultHeight);
    Rebuild(1);
    Lift(1);
    Hover(655,200);
    assert(drag.edge==1);
    SendMessageW(dialog,WM_TIMER,turnTimer,0);
    assert(page==0 && drag.previewPage==1 && drag.to==10 && !drag.edge);
    assert(PreviewIndex(0)==10 && PreviewIndex(1)==-1 && PreviewIndex(2)==-1);
    Release(455,200); // empty slot on the final page appends
    assert(selected==10 && page==1 && lib->Find(L":pendulum")==10);
    Lift(1);
    SendMessageW(dialog,WM_MOUSEWHEEL,MAKEWPARAM(MK_LBUTTON,WHEEL_DELTA),0);
    Hover(277,105);
    assert(drag.previewPage==0 && PreviewIndex(2)==1);
    Release(277,105);
    assert(selected==1 && page==0 && lib->Find(L":pendulum")==1);
    Lift(0);
    ReleaseCapture();
    assert(!drag.ghost && selected==1);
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
    Send(IDC_RESET_SIZE,BM_CLICK);
    assert(totalWidth==defaultWidth && totalHeight==defaultHeight && pageSize==9);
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
    assert(OpenLibrary(nullptr,file));
    assert(lib->Find(L":pendulum")==1 && lib->sort==1 && lib->Find(media)>=0);
    CloseSettings();
    assert(!ImportOnline(media));
    assert(DeleteFileW(media));
    assert(DeleteFileW(file));
    CoUninitialize();
    return 0;
}
