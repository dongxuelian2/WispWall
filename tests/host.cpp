// Simulate power notifications and multiple monitors without touching a live desktop.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <windows.h>
#include <shellapi.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "ui.h"

#include "daily.h"

namespace simulation {
DWORD persisted=2;
int refreshCount, notified, removed, queryCount, writes;
bool failWrite=false,failListen=false,covered=false;
BYTE plug=0;
std::wstring tooltip,report;
LONG Read(HKEY user,const wchar_t* key,const wchar_t* item,DWORD flags,DWORD*,void* out,DWORD* size){
  if (!wcscmp(item,L"WispWall")) return ERROR_FILE_NOT_FOUND; // no startup restore
  assert(user==HKEY_CURRENT_USER && !wcscmp(key,L"Software\\WispWall")&&!wcscmp(item,L"PauseOnBattery"));
  assert(flags==RRF_RT_REG_DWORD && *size==sizeof(persisted));
  memcpy(out,&persisted,sizeof(persisted));
  return ERROR_SUCCESS;
}
LONG Write(HKEY user,const wchar_t* key,const wchar_t* item,DWORD type,const void* data,DWORD size){
  assert(user==HKEY_CURRENT_USER && !wcscmp(key,L"Software\\WispWall")&&!wcscmp(item,L"PauseOnBattery"));
  assert(type==REG_DWORD && size==sizeof(persisted));
  if(failWrite)return ERROR_ACCESS_DENIED;
  ++writes;memcpy(&persisted,data,size);return ERROR_SUCCESS;
}
BOOL Source(SYSTEM_POWER_STATUS* s){++queryCount;s->ACLineStatus=plug;return TRUE;}
HPOWERNOTIFY Listen(HANDLE,const GUID* key,DWORD){
  assert(*key==GUID_ACDC_POWER_SOURCE);
  ++notified;return failListen?nullptr:reinterpret_cast<HPOWERNOTIFY>(2);
}
BOOL Unlisten(HPOWERNOTIFY){++removed;return TRUE;}
BOOL Icon(DWORD,NOTIFYICONDATAW* data){tooltip=data->szTip;return TRUE;}
BOOL Report(HWND,const wchar_t* text){report=text;return TRUE;}
}
#define RegGetValueW simulation::Read
#define RegSetKeyValueW simulation::Write
#define GetSystemPowerStatus simulation::Source
#define RegisterPowerSettingNotification simulation::Listen
#define UnregisterPowerSettingNotification simulation::Unlisten
#define Shell_NotifyIconW simulation::Icon
#define SetWindowTextW simulation::Report
#include "main.cpp"

namespace update {
void Start(HWND){}
void Tick(){}
Status updates{};
const Status& Get(){return updates;}
bool TakeOver(const wchar_t*,HANDLE&,Desktop&){return false;}
bool Relaunch(HANDLE,const wchar_t*,HANDLE,const Desktop&){return false;}
}
bool OnlineDownloading(){return false;}
bool SpaceDownloading(){return false;}
bool CollectionDownloading(){return false;}
void SyncPlayback(){ ++simulation::refreshCount; }
void SyncSettings(){}
void ShowSettings(HWND){}
void SwitchTab(int){}
bool SettingsOpen(){return false;}
HICON AppIcon(){return nullptr;}
bool FilterSettings(MSG*){return false;}
void CloseSettings(){}

bool IsMonitorCovered(HMONITOR){return simulation::covered;}
HWND CreateWallpaperWindow(const wchar_t*,HINSTANCE,HMONITOR){assert(false);return nullptr;}
bool PositionWallpaperWindow(HWND,HMONITOR){assert(false);return false;}
bool WallpaperAttached(HWND){return true;}
void DestroyWallpaperWindow(HWND window){assert(!window);}
Renderer* CreateVideo(){return nullptr;}
Renderer* CreateAnimation(){return nullptr;}
Renderer* CreateWeb(){return nullptr;}
Renderer* CreateScene(){return nullptr;}
Renderer* CreatePendulum(){return nullptr;}
Renderer* CreateElements(){return nullptr;}
struct Fake final:Renderer {
 HRESULT Open(HWND,const wchar_t*,const Options&) override{return S_OK;}
 HRESULT SetPlaying(bool) override{return S_OK;}
 void Resize() override{}
};
void Power(DWORD value,GUID kind=GUID_ACDC_POWER_SOURCE,DWORD bytes=4){
 struct { GUID id;DWORD size;DWORD value;} data{kind,bytes,value};
 assert(Control(nullptr,WM_POWERBROADCAST,PBT_POWERSETTINGCHANGE,reinterpret_cast<LPARAM>(&data))==TRUE);
}
int main(){
 Fake renderer;
 Slot scene{};
 Options audio{60,100,120,true};
 scene.Configure({Kind::Scene,L":turbulence"},audio);
 assert(!scene.Interactive());
 scene.playing=true;
 assert(scene.Interactive() && scene.options.audio);
 scene.Configure({Kind::Scene,L"C:\\Example.WWP"},audio);
 assert(!scene.Interactive() && !scene.options.audio);
 count=1;watching=tracking=true;
 slots[0].source.kind=Kind::Video;slots[0].playing=true;
 slots[0].renderer=&renderer;slots[0].window=(HWND)(INT_PTR)2;
 auto& playing=slots[0].playing;
 LoadBatteryPolicy();
 assert(!PauseOnBattery()&&!BatteryBlocked()&&!Blocked()&&!simulation::queryCount);
 Power(PoDc); assert(!Blocked()&&playing);
 simulation::failWrite=true;
 assert(!SetBatteryPause(true)&&!BatteryBlocked()&&!PauseOnBattery());
 simulation::failWrite=false;
 assert(SetBatteryPause(true)&&BatteryBlocked()&&Blocked()&&!playing&&simulation::persisted==1);
 assert(simulation::tooltip.find(L"电池")!=std::wstring::npos);
 Report();assert(simulation::report.find(L"state=battery")!=std::wstring::npos);
 auto updates=simulation::refreshCount;
 Power(PoDc);Power(PoAc,GUID_ACDC_POWER_SOURCE,1);Power(8);
 assert(simulation::refreshCount==updates&&!playing);
 PausePlayback(true);Power(PoAc);
 assert(!BatteryBlocked()&&Blocked()&&!playing&&PlaybackPaused());
 Report();assert(simulation::report.find(L"state=paused")!=std::wstring::npos);
 PausePlayback(false);assert(playing&&!Blocked());
 Power(PoDc);PausePlayback(false);assert(!playing&&BatteryBlocked()&&!PlaybackPaused());
 Control(nullptr,WM_WTSSESSION_CHANGE,WTS_SESSION_LOCK,0);
 Power(PoAc);assert(!playing&&Blocked()&&!BatteryBlocked());
 Control(nullptr,WM_WTSSESSION_CHANGE,WTS_SESSION_UNLOCK,0);assert(playing);
 Power(0,GUID_SESSION_DISPLAY_STATUS);Power(PoDc);Power(PoAc);assert(!playing&&off);
 Power(1,GUID_SESSION_DISPLAY_STATUS);assert(playing);
 Control(nullptr,WM_POWERBROADCAST,PBT_APMSUSPEND,0);assert(!playing&&suspended);
 simulation::plug=0;
 Control(nullptr,WM_POWERBROADCAST,PBT_APMRESUMEAUTOMATIC,0);assert(!playing&&BatteryBlocked());
 simulation::plug=255;
 Control(nullptr,WM_POWERBROADCAST,PBT_APMRESUMESUSPEND,0);assert(!playing&&BatteryBlocked());
 simulation::covered=true;Power(PoAc);assert(!playing&&!BatteryBlocked()&&slots[0].covered);
 simulation::covered=false;Power(PoDc);
 assert(SetBatteryPause(false)&&playing&&!PauseOnBattery()&&!BatteryBlocked()&&simulation::removed==1);
 Power(PoDc);assert(playing&&!BatteryBlocked());
 simulation::failListen=true;simulation::plug=1;
 assert(SetBatteryPause(true)&&playing);
 simulation::plug=0;
 Control(nullptr,WM_POWERBROADCAST,PBT_APMPOWERSTATUSCHANGE,0);assert(!playing&&BatteryBlocked());
 simulation::plug=1;
 Control(nullptr,WM_POWERBROADCAST,PBT_APMPOWERSTATUSCHANGE,0);assert(playing&&!BatteryBlocked());
 ConfigureBattery(false);assert(simulation::persisted==1&&!PauseOnBattery());
 simulation::plug=0;LoadBatteryPolicy();
 assert(PauseOnBattery()&&BatteryBlocked());
 slots[0].renderer=nullptr;
 slots[0].window=nullptr;
 count=2;
 for(unsigned i=0;i<2;++i) {
     StringCchPrintfW(screens[i].device,CCHDEVICENAME,L"Display %u",i+1);
     StringCchCopyW(slots[i].device,CCHDEVICENAME,screens[i].device);
     slots[i].source.kind=Kind::Video;
     slots[i].source.path[0]=i?L'B':L'A';
 }
 const Source a=slots[0].source,b=slots[1].source;
 login::Saved rows[limit]{};
 assert(CaptureDesktop(rows)==2 && rows[0].path[0]==L'A' && rows[1].path[0]==L'B');
 assert(!wcscmp(rows[1].device,screens[1].device));
 assert(!CancelSource(0,a) && !CancelSource(1,b) && !CancelSource(3,a));
 assert(slots[0].Active() && slots[1].Active());
 assert(CancelSource(1,a) && !slots[0].Active() && slots[1].Active());
 slots[0]=slots[1];
 StringCchCopyW(slots[0].device,CCHDEVICENAME,screens[0].device);
 assert(CancelSource(0,b) && !Any());
 MSG msg{};
 update::updates.state=update::State::Downloading;
 SettingsClosed();
 assert(!PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE));
 update::updates.state=update::State::InstallFailed;
 SettingsClosed();
 assert(PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE) && msg.message==WM_QUIT);
 std::puts("Power events, pause precedence and monitor-specific cancellation passed.");
}
