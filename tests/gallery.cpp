// Hidden dialog. All host calls and login changes are replaced with test doubles.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include "../src/ui.cpp"

static int applied=0,closed=0;
static bool automatic=false;
static Source chosen{Kind::Scene,L":turbulence"};
bool ApplySource(unsigned m,const wchar_t* path,const Options& o,bool) {
    assert(m==1 && o.fps==60 && o.scale==100 && o.inputHz==120);
    ++applied;
    return !ResolveSource(path,chosen);
}
bool ReadOptions(unsigned,Source& s,Options& o,bool& global) {
    s=chosen;o={};global=false;return true;
}
void SettingsClosed(){++closed;}
void StopUsing(const wchar_t*) {}
bool StartsAtLogin(){return automatic;}
bool StartAtLogin(bool enabled){automatic=enabled;return true;}

int main() {
    assert(SUCCEEDED(CoInitialize(nullptr)));
    wchar_t dir[MAX_PATH],file[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,dir));
    assert(GetTempFileNameW(dir,L"WLG",0,file));
    assert(DeleteFileW(file));
    assert(OpenLibrary(nullptr,file));
    assert(!IsWindowVisible(dialog));
    assert(selected==1 && lib->count==7);
    assert(MonitorChoice()==1 && Send(IDC_SORT,CB_GETCURSEL)==0);
    Send(IDC_CARD+2,BM_CLICK);
    assert(selected==2 && !applied);
    Send(IDOK,BM_CLICK);
    assert(applied==1 && SettingsOpen() && chosen.kind==Kind::Elements);
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDC_CARD,BN_DBLCLK),LPARAM(Item(IDC_CARD)));
    assert(applied==2 && SettingsOpen() && chosen.kind==Kind::Pendulum);
    Send(IDC_DOWN,BM_CLICK);
    assert(selected==1 && lib->Find(L":pendulum")==1);
    Send(IDC_REMOVE,BM_CLICK);
    assert(lib->Find(L":pendulum")==-1);
    Send(IDC_UNDO,BM_CLICK);
    assert(lib->Find(L":pendulum")==1);
    SetDlgItemTextW(dialog,IDC_SEARCH,L"周期表");
    assert(filtered==1 && selected==2);
    ClearSearch();Rebuild(0);
    Send(IDC_SORT,CB_SETCURSEL,1);
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDC_SORT,CBN_SELCHANGE),LPARAM(Item(IDC_SORT)));
    assert(!CanMove() && lib->sort==1);
    Send(IDC_STARTUP,BM_CLICK);
    assert(automatic);
    Send(IDCANCEL,BM_CLICK);
    assert(!SettingsOpen() && closed==1);
    assert(OpenLibrary(nullptr,file));
    assert(lib->Find(L":pendulum")==1 && lib->sort==1);
    CloseSettings();
    assert(DeleteFileW(file));
    CoUninitialize();
}
