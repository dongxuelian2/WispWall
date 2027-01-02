#include "ui.h"
#include "coverage.h"
#include "desktop.h"
#include "collection.h"
#include "login.h"
#include "daily.h"
#include "update.h"
#include "update_install.h"
#include <shellapi.h>
#include <shobjidl.h>
#include <wtsapi32.h>
#include <oleacc.h>
#include <roapi.h>
#include <strsafe.h>
#include <wrl/client.h>
#include <cwchar>
#include <memory>
#include <new>

namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t controlClass[] = L"WispWall.Control.1", wallClass[] = L"WispWall.Surface";
constexpr UINT trayEvent = WM_APP+1, inspect = WM_APP+2, retry = WM_APP+3, failure = WM_APP+4;
constexpr UINT refreshTimer = 1, retryTimer = 2, dailyTimer = 3;
constexpr unsigned limit = daily::monitors;
HINSTANCE instance;
HWND control;
HANDLE single;
UINT taskbar;
bool manual, locked, off, suspended, global, watching, input, pending, busy, shuttingDown;
daily::State schedule;
DWORD attempted;
bool choosing, tracking;
struct Previous {
    Source before, after;
    Options options;
    unsigned monitor=0;
    void Clear() { before.kind=Kind::None; }
} previous;
unsigned count;
HWINEVENTHOOK hooks[7];
HPOWERNOTIFY power;
constexpr wchar_t batteryValue[]=L"PauseOnBattery";
HPOWERNOTIFY powerSource;
bool pauseOnBattery, batteryBlocked;
enum class Action : unsigned { Settings, Play, Pause, Resume, Stop, Status, Restore };
struct Request {
    Action action = Action::Settings;
    unsigned monitor = 1;
    Options options;
    bool globalPause = false;
    wchar_t path[1024]{};
};

struct Screen {
    HMONITOR monitor;
    wchar_t device[CCHDEVICENAME];
    RECT bounds;
};
Screen screens[limit];

struct Slot;
Slot *pressed, *hovered;

struct Slot {
    wchar_t device[CCHDEVICENAME]{};
    Source source;
    Options options{0,0,0,false}; // inactive slots stay in zero-initialized storage
    HWND window = nullptr;
    Renderer* renderer = nullptr;
    bool covered = false, playing = false, acceptsMouse = false;
    LONGLONG mouseTime = 0;

    bool Active() const { return source.kind != Kind::None; }
    bool Interactive() const { return playing && acceptsMouse; }
    void Configure(const Source& src, const Options& settings) {
        source = src;
        options = settings;
        // Classify once, outside the high-frequency raw mouse event path.
        const bool passive = IsPointScene(src);
        if (passive) options.audio = false;
        acceptsMouse = !passive && (src.kind == Kind::Scene || src.kind == Kind::Pendulum ||
                                    src.kind == Kind::Web || src.kind == Kind::Elements);
    }
    void Detach() {
        if (hovered == this) hovered = nullptr;
        if (pressed == this) pressed = nullptr;
        auto old = renderer;
        renderer = nullptr;
        playing = false;
        if (window) SetWindowLongPtrW(window,GWLP_USERDATA,0);
        delete old;
        DestroyWallpaperWindow(window);
        window = nullptr;
    }
    void Clear() {
        Detach();
        *this = {};
    }
    HRESULT Start(HMONITOR monitor) {
        if (renderer) return S_OK;
        window = CreateWallpaperWindow(wallClass,instance,monitor);
        if (!window) return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
        switch (source.kind) {
        case Kind::Video: renderer = CreateVideo(); break;
        case Kind::Animation: renderer = CreateAnimation(); break;
        case Kind::Web: renderer = CreateWeb(); break;
        case Kind::Scene: renderer = CreateScene(); break;
        case Kind::Pendulum: renderer = CreatePendulum(); break;
        case Kind::Elements: renderer = CreateElements(); break;
        default: return E_INVALIDARG;
        }
        if (!renderer) return E_NOTIMPL;
        HRESULT hr = renderer->Open(window,source.path,options);
        if (FAILED(hr)) return hr;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        ShowWindow(window,SW_SHOWNOACTIVATE);
        return S_OK;
    }
};
Slot slots[limit];

BOOL CALLBACK Collect(HMONITOR monitor, HDC, LPRECT, LPARAM) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor,&info)) {
        unsigned i = count++;
        if ((info.dwFlags & MONITORINFOF_PRIMARY) && i) {
            for (unsigned j=i; j>0; --j) screens[j] = screens[j-1];
            i = 0;
        }
        screens[i].monitor = monitor;
        screens[i].bounds = info.rcMonitor;
        StringCchCopyW(screens[i].device,CCHDEVICENAME,info.szDevice);
    }
    return count < limit;
}
Screen* FindScreen(const Slot& slot) {
    for (unsigned i=0; i<count; ++i)
        if (!lstrcmpiW(screens[i].device,slot.device)) return &screens[i];
    return nullptr;
}
Slot* FindSlot(const Screen& screen) {
    for (auto& slot : slots)
        if (slot.Active() && !lstrcmpiW(screen.device,slot.device)) return &slot;
    return nullptr;
}
bool Any() {
    for (auto& slot : slots) if (slot.Active()) return true;
    return false;
}
bool Blocked() { return manual || off || locked || suspended || batteryBlocked; }

// Keep the last known source over a transient unknown reading during resume.
void ReadPowerSource() {
    SYSTEM_POWER_STATUS state{};
    if (pauseOnBattery && GetSystemPowerStatus(&state) && state.ACLineStatus<=1)
        batteryBlocked=state.ACLineStatus==0;
}
void ConfigureBattery(bool enabled) {
    pauseOnBattery=enabled;
    if (enabled) {
        if (!powerSource) powerSource=RegisterPowerSettingNotification(
            control,&GUID_ACDC_POWER_SOURCE,DEVICE_NOTIFY_WINDOW_HANDLE);
        ReadPowerSource();
    } else {
        if (powerSource) UnregisterPowerSettingNotification(powerSource);
        powerSource=nullptr;
        batteryBlocked=false;
    }
}
void LoadBatteryPolicy() {
    DWORD value=0, bytes=sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER,login::stateKey,batteryValue,RRF_RT_REG_DWORD,
                     nullptr,&value,&bytes)==ERROR_SUCCESS && value==1) ConfigureBattery(true);
}

void Tray(DWORD command, const wchar_t* info = nullptr) {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = control;
    data.uID = 1;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = trayEvent;
    data.hIcon = AppIcon();
    StringCchCopyW(data.szTip,ARRAYSIZE(data.szTip),manual ? L"WispWall · 手动暂停" :
                   batteryBlocked ? L"WispWall · 电池供电，已自动暂停" : L"WispWall · 壁纸设置");
    if (info) {
        data.uFlags |= NIF_INFO;
        data.dwInfoFlags = NIIF_WARNING;
        StringCchCopyW(data.szInfoTitle,ARRAYSIZE(data.szInfoTitle),L"WispWall");
        StringCchCopyW(data.szInfo,ARRAYSIZE(data.szInfo),info);
    }
    Shell_NotifyIconW(command,&data);
}
bool Warn(const wchar_t* text) {
    MessageBoxW(control,text,L"WispWall",MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
    return false;
}
void Failed(Slot& slot, HRESULT hr) {
    wchar_t message[256];
    StringCchPrintfW(message,ARRAYSIZE(message),L"%ls 无法加载壁纸 (0x%08lX)。%ls",slot.device,DWORD(hr),
        slot.source.kind == Kind::Web ? L"请检查 WebView2 运行时、加载器和网页路径。" :
        slot.source.kind == Kind::Video ? L"请检查视频格式和系统媒体解码器。" :
        L"请检查文件、显卡驱动和着色器。");
    slot.Clear();
    if (choosing) return;
    if (Any() || schedule.date) Tray(NIM_MODIFY,message);
    else { Warn(message); if (!SettingsOpen()) PostQuitMessage(1); }
    SyncSettings();
}

LRESULT CALLBACK Surface(HWND w, UINT msg, WPARAM a, LPARAM b) {
    auto slot = reinterpret_cast<Slot*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (slot) {
        if (msg == WM_NCDESTROY) {
            slot->window = nullptr;
            SetWindowLongPtrW(w,GWLP_USERDATA,0);
            PostMessageW(control,retry,0,0);
        } else if (msg == WM_RENDER_ERROR) {
            PostMessageW(control,failure,a,reinterpret_cast<LPARAM>(w));
            return 0;
        } else if (slot->renderer) {
            if (msg == WM_SIZE) slot->renderer->Resize();
            if (msg == WM_TIMER || (msg >= WM_APP+100 && msg < WM_APP+200)) {
                slot->renderer->Message(msg,a,b);
                return 0;
            }
            if (msg == WM_PAINT) {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(w,&ps);
                if (slot->playing) slot->renderer->Paint(dc);
                EndPaint(w,&ps);
                return 0;
            }
        }
    }
    return DefWindowProcW(w,msg,a,b);
}

// Passive raw input leaves Explorer in charge of hit testing, box selection,
// drag/drop and context menus. No mouse hook, cursor polling or input injection.
HWND desktopList;
ComPtr<IAccessible> desktopIcons;
POINT lastPoint;
bool Blank(POINT p) {
    HWND hit = WindowFromPoint(p);
    wchar_t name[64];
    if (!hit || !GetClassNameW(hit,name,ARRAYSIZE(name))) return false;
    DWORD shell = 0, pid = 0;
    GetWindowThreadProcessId(GetShellWindow(),&shell);
    GetWindowThreadProcessId(hit,&pid);
    if (!shell || pid != shell) return false;
    if (!lstrcmpW(name,L"WorkerW") || !lstrcmpW(name,L"Progman") ||
        !lstrcmpW(name,L"SHELLDLL_DefView")) return true;
    if (lstrcmpW(name,L"SysListView32")) return false;
    HWND parent = GetParent(hit);
    if (!GetClassNameW(parent,name,ARRAYSIZE(name)) || lstrcmpW(name,L"SHELLDLL_DefView")) return false;
    if (desktopList != hit || !desktopIcons) {
        desktopIcons.Reset();
        desktopList = hit;
        if (FAILED(AccessibleObjectFromWindow(hit,OBJID_CLIENT,IID_PPV_ARGS(&desktopIcons))) ||
            !desktopIcons) return false;
    }
    VARIANT child{};
    auto icons = desktopIcons;
    HRESULT hr = icons->accHitTest(p.x,p.y,&child);
    bool blank = hr == S_OK && child.vt == VT_I4 && child.lVal == CHILDID_SELF;
    VariantClear(&child);
    if (FAILED(hr)) desktopIcons.Reset();
    return blank;
}

void RawMouse(HRAWINPUT handle) {
    RAWINPUT raw{};
    UINT bytes = sizeof(raw);
    if (GetRawInputData(handle,RID_INPUT,&raw,&bytes,sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        raw.header.dwType != RIM_TYPEMOUSE) return;
    USHORT flags = raw.data.mouse.usButtonFlags;
    POINT p;
    if (!GetCursorPos(&p)) return;
    HMONITOR monitor = MonitorFromPoint(p,MONITOR_DEFAULTTONULL);
    Slot* target = nullptr;
    for (auto& slot : slots) if (slot.Interactive()) {
        auto screen = FindScreen(slot);
        if (screen && screen->monitor == monitor) { target = &slot; break; }
    }
    if (target && !flags) {
        LARGE_INTEGER now, hz;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&hz);
        if ((now.QuadPart-target->mouseTime)*target->options.inputHz < hz.QuadPart) return;
        target->mouseTime = now.QuadPart;
    }
    if (target && ((pressed && pressed != target) || !Blank(p) ||
                   !target->Interactive() || !ScreenToClient(target->window,&p))) target = nullptr;
    if (hovered != target) {
        if (hovered && hovered->Interactive())
            hovered->renderer->Mouse(WM_MOUSELEAVE,0,lastPoint);
        hovered = target;
    }
    if (pressed && (flags & RI_MOUSE_LEFT_BUTTON_UP)) {
        if (pressed->Interactive()) pressed->renderer->Mouse(WM_LBUTTONUP,0,target ? p : lastPoint);
        pressed = nullptr;
    } else if (target) {
        if (flags & RI_MOUSE_LEFT_BUTTON_DOWN) {
            pressed = target;
            target->renderer->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,p);
        } else if (flags & RI_MOUSE_WHEEL) {
            target->renderer->Mouse(WM_MOUSEWHEEL,MAKEWPARAM(0,raw.data.mouse.usButtonData),p);
        } else if (!flags && (pressed || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))) {
            target->renderer->Mouse(WM_MOUSEMOVE,pressed ? MK_LBUTTON : 0,p);
        }
        lastPoint = p;
    }
}

void UpdateInput() {
    bool needed = false;
    for (auto& slot : slots) if (slot.Interactive()) needed = true;
    if (pressed && !pressed->Interactive()) pressed = nullptr;
    if (hovered && !hovered->Interactive()) hovered = nullptr;
    if (!needed) {
        desktopIcons.Reset();
        desktopList = nullptr;
    }
    if (needed == input) return;
    RAWINPUTDEVICE mouse{1,2,DWORD(needed ? RIDEV_INPUTSINK : RIDEV_REMOVE),needed ? control : nullptr};
    if (RegisterRawInputDevices(&mouse,1,sizeof(mouse))) input = needed;
}

void RefreshLater(UINT ms = 130) {
    if (!pending && !shuttingDown) pending = SetTimer(control,refreshTimer,ms,nullptr) != 0;
}
void CALLBACK Changed(HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
    if (pending || Blocked() || shuttingDown) return;
    if (event >= EVENT_OBJECT_CREATE && (object != OBJID_WINDOW || child != CHILDID_SELF ||
        !w || (GetWindowLongW(w,GWL_STYLE) & WS_CHILD))) return;
    RefreshLater();
}
void TrackCoverage(bool needed) {
    if (needed==tracking) return;
    tracking=needed;
    if (!needed) {
        for (auto& hook : hooks) if (hook) { UnhookWinEvent(hook); hook=nullptr; }
        return;
    }
    constexpr DWORD ranges[][2] = {
        {EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MOVESIZEEND,EVENT_SYSTEM_MOVESIZEEND},
        {EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND},
        {EVENT_OBJECT_DESTROY,EVENT_OBJECT_HIDE},
        {EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE},
        {EVENT_OBJECT_CLOAKED,EVENT_OBJECT_UNCLOAKED},
        {EVENT_SYSTEM_DESKTOPSWITCH,EVENT_SYSTEM_DESKTOPSWITCH}
    };
    for (unsigned i=0; i<ARRAYSIZE(ranges); ++i)
        hooks[i] = SetWinEventHook(ranges[i][0],ranges[i][1],nullptr,Changed,0,0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}
void Watch() {
    if (!watching) {
        watching=true;
        Tray(NIM_ADD);
        WTSRegisterSessionNotification(control,NOTIFY_FOR_THIS_SESSION);
        power=RegisterPowerSettingNotification(control,&GUID_SESSION_DISPLAY_STATUS,DEVICE_NOTIFY_WINDOW_HANDLE);
    }
    // A daily schedule with only a static image needs no coverage hooks.
    TrackCoverage(Any());
}

// Coverage events are coalesced. No repeating visibility probe is installed.
void Refresh(bool layout = false) {
    if (busy || shuttingDown) { RefreshLater(); return; }
    busy = true;
    if (layout) {
        count = 0;
        EnumDisplayMonitors(nullptr,nullptr,Collect,0);
    }
    bool anyCovered = false, retryShell = false;
    for (auto& slot : slots) if (slot.Active()) {
        auto screen = FindScreen(slot);
        if (!screen || (slot.renderer && (!slot.window ||
            ((layout || !WallpaperAttached(slot.window)) &&
             !PositionWallpaperWindow(slot.window,screen->monitor))))) slot.Detach();
        if (!screen) continue;
        if (!Blocked()) slot.covered = IsMonitorCovered(screen->monitor);
        anyCovered |= slot.covered;
    }
    for (auto& slot : slots) if (slot.Active()) {
        auto screen = FindScreen(slot);
        if (!screen) continue;
        bool run = !(Blocked() || slot.covered || (global && anyCovered));
        if (run && !slot.renderer) {
            HRESULT hr = slot.Start(screen->monitor);
            if (hr == HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE)) {
                slot.Detach();
                retryShell = true;
                continue;
            }
            if (FAILED(hr)) { Failed(slot,hr); continue; }
        }
        if (slot.playing != run) {
            HRESULT hr = slot.renderer->SetPlaying(run);
            if (FAILED(hr)) { Failed(slot,hr); continue; }
            slot.playing = run;
        }
    }
    if (retryShell) SetTimer(control,retryTimer,2000,nullptr);
    UpdateInput();
    TrackCoverage(Any());
    busy = false;
}

// A single display is identified by its desktop rectangle, not the order
// returned by IDesktopWallpaper (which can differ from EnumDisplayMonitors).
HRESULT DesktopImage(unsigned monitor,const wchar_t* set,LPWSTR* current=nullptr) {
    ComPtr<IDesktopWallpaper> desktop;
    HRESULT hr = CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop));
    if (FAILED(hr)) return hr;
    if (!monitor) return set ? desktop->SetWallpaper(nullptr,set) : E_INVALIDARG;
    UINT n = 0;
    hr = desktop->GetMonitorDevicePathCount(&n);
    if (FAILED(hr)) return hr;
    for (UINT i=0; i<n; ++i) {
        LPWSTR device = nullptr;
        if (FAILED(desktop->GetMonitorDevicePathAt(i,&device))) continue;
        RECT r;
        bool match = SUCCEEDED(desktop->GetMonitorRECT(device,&r)) && EqualRect(&r,&screens[monitor-1].bounds);
        if (match) hr = current ? desktop->GetWallpaper(device,current) : desktop->SetWallpaper(device,set);
        CoTaskMemFree(device);
        if (match) return hr;
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}
HRESULT SetImage(const Source& src,unsigned monitor) {
    return DesktopImage(monitor,src.path);
}
} // namespace

bool DailyEnabled() { return schedule.date!=0; }
unsigned DailyMonitor() { return schedule.monitor; }
static void CheckDaily(bool rearm);

bool StartsAtLogin() { return login::Enabled(); }

static unsigned CaptureDesktop(login::Saved (&rows)[limit]) {
    unsigned n=0;
    for (auto& s : slots) if (s.Active()) {
        auto& r=rows[n++];
        StringCchCopyW(r.device,ARRAYSIZE(r.device),s.device);
        StringCchCopyW(r.path,ARRAYSIZE(r.path),s.source.path);
        r.fps=s.options.fps;
        r.scale=s.options.scale;
        r.input=s.options.inputHz;
        r.audio=s.options.audio;
        r.global=global;
    }
    return n;
}
static bool RememberDesktop() {
    login::Saved rows[limit]{};
    unsigned n=CaptureDesktop(rows);
    return login::Write(rows,n);
}
bool RestartForUpdate(HANDLE executable) {
    if (shuttingDown || busy || choosing) return false;
    if (OnlineDownloading() || SpaceDownloading() || CollectionDownloading())
        return Warn(L"有壁纸正在下载，请等下载完成后再更新。");
    update::Desktop desktop{};
    desktop.count=CaptureDesktop(desktop.rows);
    desktop.paused=manual;
    desktop.global=global;
    desktop.visible=SettingsOpen();
    if (!update::Relaunch(executable,update::Get().version,single,desktop)) return false;
    shuttingDown=true;
    PostQuitMessage(0);
    return true;
}
bool StartAtLogin(bool enabled) {
    if (enabled && !RememberDesktop()) return false;
    return login::Toggle(enabled);
}
static void RememberIfEnabled() {
    if (StartsAtLogin() && !RememberDesktop()) Tray(NIM_MODIFY,L"无法保存登录恢复设置。");
}
void SetGlobalPause(bool enabled) {
    if (global == enabled) return;
    global = enabled;
    Refresh();
    RememberIfEnabled();
}
bool PlaybackPaused() { return manual; }
bool PauseOnBattery() { return pauseOnBattery; }
bool BatteryBlocked() { return batteryBlocked; }
bool SetBatteryPause(bool enabled) {
    if (enabled==pauseOnBattery) return true;
    DWORD value=enabled ? 1 : 0;
    if (RegSetKeyValueW(HKEY_CURRENT_USER,login::stateKey,batteryValue,REG_DWORD,
                        &value,sizeof(value))!=ERROR_SUCCESS) return false;
    const bool wasBlocked=batteryBlocked;
    ConfigureBattery(enabled);
    if (wasBlocked!=batteryBlocked) {
        if (watching) Tray(NIM_MODIFY);
        if (!Blocked()) CheckDaily(false);
        Refresh();
    }
    SyncPlayback();
    return true;
}
void PausePlayback(bool pause) {
    manual = pause;
    Tray(NIM_MODIFY);
    if (!pause) CheckDaily(false);
    Refresh();
    SyncPlayback();
}
static void RestoreDesktop(const login::Saved* rows,unsigned n,bool show=false) {
    for (unsigned i=0;i<n;++i) {
        const auto& r=rows[i];
        if (!login::Valid(r)) continue;
        Source src{};
        if (ResolveSource(r.path,src) || src.kind==Kind::Image) continue;
        for (unsigned j=0;j<count;++j) {
            if (lstrcmpiW(screens[j].device,r.device)) continue;
            Slot& slot=slots[j];
            StringCchCopyW(slot.device,ARRAYSIZE(slot.device),r.device);
            slot.Configure(src,{r.fps,r.scale,r.input,r.audio!=0});
            global=r.global!=0;
        }
    }
    if (show) { ShowSettings(control); SwitchTab(3); }
    if (!Any() && !DailyEnabled()) { if (!SettingsOpen()) PostQuitMessage(0); return; }
    Watch();
    CheckDaily(false);
    Refresh();
}

// A static image has no renderer slot. Check the real Windows wallpaper
// rather than relying on a stale path. Never import the user's unrelated
// desktop background into the library when opening the settings window.
static bool Current(unsigned monitor,Source& src,Options& options,daily::Pool* pool=nullptr,
                    const Source* expected=nullptr) {
    src={};
    options={};
    if (monitor>count || !count) return false;
    std::unique_ptr<Library> loaded;
    const Library* catalog=pool ? &pool->library : nullptr;
    bool uniform=true;
    for (unsigned i=0; i<count; ++i) {
        if (monitor && monitor!=i+1) continue;
        Source value;
        Options settings;
        if (auto slot=FindSlot(screens[i])) {
            value=slot->source;
            settings=slot->options;
        } else {
            LPWSTR path=nullptr;
            if (SUCCEEDED(DesktopImage(i+1,nullptr,&path)) && path && *path) {
                if (expected) {
                    if (expected->kind==Kind::Image && !lstrcmpiW(expected->path,path)) value=*expected;
                } else {
                    if (!catalog && !loaded) {
                        loaded.reset(new(std::nothrow) Library);
                        if (loaded && loaded->Load()) catalog=loaded.get();
                    }
                    int pos=catalog ? catalog->Find(path) : -1;
                    if (pos>=0 && catalog->items[pos].kind==Kind::Image) value=catalog->items[pos];
                }
            }
            CoTaskMemFree(path);
        }
        if (pool) pool->Avoid(value.path);
        if (value.kind==Kind::None) uniform=false;
        else if (src.kind==Kind::None) { src=value; options=settings; }
        else if (!daily::Same(src,value) || !daily::SameOptions(options,settings)) uniform=false;
        if (!uniform && !pool) break;
    }
    if (!uniform) { src={}; options={}; }
    return uniform;
}
bool ReadOptions(unsigned m, Source& src, Options& options, bool& globalPause) {
    globalPause=global;
    return Current(m,src,options);
}

#include "image_history.h"
static bool ApplyResolved(unsigned monitor,const Source& src,const Options& options,bool globalPause) {
    busy = true;
    if (src.kind == Kind::Image && (!RememberImage(monitor,src.path) || !FinishImage(SetImage(src,monitor)))) {
        busy = false;
        return choosing ? false : Warn(L"Windows 无法设置此图片，请检查图片格式和系统个性化设置。");
    }
    if (!monitor) for (auto& slot : slots) slot.Clear();
    for (unsigned i=0; i<count; ++i) {
        if (monitor && monitor != i+1) continue;
        auto slot = FindSlot(screens[i]);
        if (slot) slot->Clear();
        if (src.kind == Kind::Image) continue;
        if (!slot) for (auto& candidate : slots) {
            if (!candidate.Active()) { slot = &candidate; break; }
        }
        if (!slot) { busy = false; return choosing ? false : Warn(L"已达到显示器数量上限。"); }
        StringCchCopyW(slot->device,CCHDEVICENAME,screens[i].device);
        slot->Configure(src,options);
    }
    global = globalPause;
    if (!choosing) manual = false;
    if (Any()) Watch();
    busy = false;
    if (Any()) {
        Tray(NIM_MODIFY);
        Refresh();
    } else {
        TrackCoverage(false);
        UpdateInput();
        if (!SettingsOpen() && !DailyEnabled()) PostQuitMessage(0);
    }
    if (src.kind!=Kind::Image) {
        for (unsigned i=0; i<count; ++i)
            if ((!monitor || monitor==i+1) && !FindSlot(screens[i])) return false;
    }
    RememberIfEnabled();
    return true;
}

static bool ArmDaily() {
    SYSTEMTIME now{};
    GetSystemTime(&now);
    return SetTimer(control,dailyTimer,daily::UntilMidnight(now),nullptr)!=0;
}
bool SetDaily(bool enabled,unsigned monitor) {
    if (busy || choosing || shuttingDown || (enabled && (!count || monitor>count))) return false;
    if (enabled==DailyEnabled() && (!enabled || monitor==DailyMonitor())) return true;
    // Enabling schedules tomorrow. The separate "shuffle now" command is
    // the only reason to replace an explicitly chosen wallpaper immediately.
    daily::State next;
    if (enabled) {
        next.monitor=monitor;
        next.date=daily::Today();
        if (!ArmDaily()) return false;
    }
    if (!daily::Write(next)) {
        if (!DailyEnabled()) KillTimer(control,dailyTimer);
        return false;
    }
    schedule=next;
    attempted=0;
    if (enabled) Watch();
    else {
        KillTimer(control,dailyTimer);
        if (!Any() && !SettingsOpen()) PostQuitMessage(0);
    }
    return true;
}

static bool AffectsDaily(unsigned monitor) {
    return DailyEnabled() && (!monitor || !DailyMonitor() || monitor==DailyMonitor());
}
static void RecordChoice(const wchar_t* path) {
    schedule.date=daily::Today();
    StringCchCopyW(schedule.last,ARRAYSIZE(schedule.last),path);
    if (!daily::Write(schedule)) Tray(NIM_MODIFY,L"无法保存每日随机的切换记录。");
}
static const daily::Folders& Downloads() {
    static daily::Folders paths;
    static bool ready=false;
    if (!ready) { paths.Locate(); ready=true; }
    return paths;
}
bool IsDownloaded(const Source& src) { return Downloads().Matches(src); }
bool ShuffleNow(unsigned monitor) {
    if (busy || choosing || shuttingDown || !count || monitor>count) return false;
    std::unique_ptr<Library> library(new(std::nothrow) Library);
    if (!library || !library->Load()) return false;
    choosing=true;
    daily::Pool pool{*library,Downloads()};
    if (AffectsDaily(monitor)) pool.Avoid(schedule.last,1);
    Source before;
    Options options;
    bool uniform=Current(monitor,before,options,&pool);
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    bool ok=pool.Pick(counter.LowPart,[&](const Source& src) {
        if (uniform && daily::Same(before,src)) return false;
        if (!ApplyResolved(monitor,src,options,global)) return false;
        previous.Clear();
        if (uniform && (daily::Eligible(before) || before.path[0]==L':') && library->Find(before.path)>=0)
            previous={before,src,options,monitor};
        if (AffectsDaily(monitor)) RecordChoice(src.path);
        return true;
    });
    choosing=false;
    if (ok) SyncSettings();
    return ok;
}
bool CanUndoShuffle(unsigned monitor) {
    if (busy || choosing || shuttingDown || previous.before.kind==Kind::None ||
        monitor!=previous.monitor) return false;
    Source current;
    Options options;
    if (!Current(monitor,current,options,nullptr,&previous.after) || !daily::Same(current,previous.after)) {
        previous.Clear();
        return false;
    }
    return true;
}
bool UndoShuffle(unsigned monitor) {
    if (!CanUndoShuffle(monitor)) return false;
    std::unique_ptr<Library> library(new(std::nothrow) Library);
    Source saved;
    if (!library || !library->Load() || library->Find(previous.before.path)<0 ||
        ResolveSource(previous.before.path,saved) || !daily::Same(saved,previous.before)) {
        previous.Clear();
        return false;
    }
    choosing=true;
    bool ok=ApplyResolved(monitor,saved,previous.options,global);
    choosing=false;
    if (ok && AffectsDaily(monitor)) RecordChoice(saved.path);
    previous.Clear();
    if (ok) SyncSettings();
    return ok;
}
static void CheckDaily(bool rearm) {
    if (shuttingDown || !DailyEnabled()) return;
    if (rearm && !ArmDaily()) Tray(NIM_MODIFY,L"无法设置每日随机计时器。");
    DWORD today=daily::Today();
    if (!schedule.Due(today,count,Blocked()) || attempted==today) return;
    if (busy || choosing) { SetTimer(control,retryTimer,400,nullptr); return; }
    attempted=today;
    ShuffleNow(DailyMonitor());
}

bool ApplySource(unsigned monitor, const wchar_t* inputPath, const Options& options, bool globalPause) {
    if (busy || choosing || shuttingDown) return false;
    if (monitor > count || !count) return Warn(L"找不到目标显示器。");
    if (!options.fps || options.fps > 240 || options.scale < 25 || options.scale > 100 ||
        !options.inputHz || options.inputHz > 120) return Warn(L"场景参数超出范围。");
    Source src;
    if (const auto problem = ResolveSource(inputPath,src)) return Warn(problem);
    previous.Clear();
    if (!ApplyResolved(monitor,src,options,globalPause)) return false;
    // An explicit CLI or UI choice wins over a pending automatic change.
    if (AffectsDaily(monitor) && schedule.date<daily::Today()) RecordChoice(src.path);
    return true;
}

bool CancelSource(unsigned monitor,const Source& expected) {
    if (busy || choosing || shuttingDown || !count || monitor>count || expected.kind==Kind::None) return false;
    Source active;
    Options settings;
    if (!Current(monitor,active,settings,nullptr,&expected) || !daily::Same(active,expected)) return false;
    busy=true;
    bool restored=true;
    if (expected.kind==Kind::Image) restored=RestoreImages(monitor,expected.path);
    else {
        for (unsigned i=0;i<count;++i) {
            if (monitor && i+1!=monitor) continue;
            if (auto slot=FindSlot(screens[i])) slot->Clear();
        }
    }
    busy=false;
    if (!restored) return false;
    previous.Clear();
    Refresh();
    RememberIfEnabled();
    return true;
}

void StopUsing(const wchar_t* path) {
    if (busy || shuttingDown) return;
    if (!lstrcmpiW(previous.before.path,path) || !lstrcmpiW(previous.after.path,path)) previous.Clear();
    busy = true;
    for (auto& slot : slots)
        if (slot.Active() && !lstrcmpiW(slot.source.path,path)) slot.Clear();
    busy = false;
    Refresh();
    RememberIfEnabled();
}

void SettingsClosed() {
    if (!Any() && !DailyEnabled() && !shuttingDown && update::Get().state!=update::State::Downloading)
        PostQuitMessage(0);
}

namespace {
bool Dispatch(const Request& request) {
    if (busy || choosing || shuttingDown) return false;
    switch (request.action) {
    case Action::Settings: ShowSettings(control); return true;
    case Action::Play: {
        bool ok = ApplySource(request.monitor,request.path,request.options,request.globalPause);
        if (ok) SyncSettings();
        return ok;
    }
    case Action::Pause:
    case Action::Resume:
        PausePlayback(request.action == Action::Pause);
        return true;
    case Action::Stop:
        if (request.monitor > count) return false;
        previous.Clear();
        if (request.monitor) {
            auto slot = FindSlot(screens[request.monitor-1]);
            if (slot) slot->Clear();
            RememberIfEnabled();
            if (Any() || DailyEnabled() || SettingsOpen()) { Refresh(); SyncSettings(); return true; }
        }
        PostQuitMessage(0);
        return true;
    default: return false;
    }
}

void Menu() {
    HMENU menu = CreatePopupMenu();
    unsigned monitor=DailyMonitor(), undoMonitor=previous.monitor;
    AppendMenuW(menu,MF_STRING,1,L"打开壁纸库…");
    AppendMenuW(menu,MF_STRING,6,L"随机换一张");
    if (CanUndoShuffle(undoMonitor)) AppendMenuW(menu,MF_STRING,7,L"恢复上一张");
    if (batteryBlocked) {
        AppendMenuW(menu,MF_STRING|MF_GRAYED,0,L"电池供电，已自动暂停");
        AppendMenuW(menu,MF_STRING|(manual ? MF_CHECKED : 0),2,L"插电后保持暂停");
    } else AppendMenuW(menu,MF_STRING,2,manual ? L"继续播放" : L"暂停全部");
    auto state=update::Get().state;
    AppendMenuW(menu,MF_STRING,5,state==update::State::Available || state==update::State::InstallFailed ?
                L"设置 · 有新版本" : L"设置…");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,4,L"退出并还原桌面");
    POINT point;
    GetCursorPos(&point);
    SetForegroundWindow(control);
    UINT id = TrackPopupMenu(menu,TPM_RETURNCMD | TPM_RIGHTBUTTON,point.x,point.y,0,control,nullptr);
    DestroyMenu(menu);
    PostMessageW(control,WM_NULL,0,0);
    if (id == 1) ShowSettings(control);
    if (id == 2) PausePlayback(!manual);
    if (id == 4) PostQuitMessage(0);
    if (id == 5) { ShowSettings(control); SwitchTab(3); }
    if (id == 6 && !ShuffleNow(monitor))
        Tray(NIM_MODIFY,L"没有其他可用的下载壁纸。");
    if (id == 7 && !UndoShuffle(undoMonitor))
        Tray(NIM_MODIFY,L"上一张壁纸已不可用。");
}
void Report() {
    wchar_t info[4096]{}, line[128];
    for (unsigned i=0; i<count; ++i) if (auto slot = FindSlot(screens[i])) {
        Statistics s = slot->renderer ? slot->renderer->Stats() : Statistics{};
        const wchar_t* state = manual ? L"paused" : locked ? L"locked" :
            (off || suspended) ? L"sleep" : batteryBlocked ? L"battery" : slot->covered ? L"covered" :
            slot->playing ? L"playing" : global ? L"global-pause" : L"waiting";
        StringCchPrintfW(line,ARRAYSIZE(line),L"monitor=%u state=%ls frames=%llu dropped=%llu seconds=%.3f\r\n",
                         i+1,state,s.frames,s.dropped,s.seconds);
        StringCchCatW(info,ARRAYSIZE(info),line);
    }
    SetWindowTextW(control,*info ? info : L"idle\r\n");
}

LRESULT CALLBACK Control(HWND w, UINT msg, WPARAM a, LPARAM b) {
    if (taskbar && msg == taskbar) {
        if (watching) Tray(NIM_ADD);
        PostMessageW(w,retry,0,0);
        return 0;
    }
    switch (msg) {
    case trayEvent:
        if (b == WM_RBUTTONUP) Menu();
        if (b == WM_LBUTTONUP) ShowSettings(w);
        return 0;
    case WM_COPYDATA: {
        auto data = reinterpret_cast<COPYDATASTRUCT*>(b);
        if (!data || data->dwData != 1 || data->cbData != sizeof(Request) || !data->lpData) return FALSE;
        Request r;
        CopyMemory(&r,data->lpData,sizeof(r));
        r.path[ARRAYSIZE(r.path)-1] = 0;
        return Dispatch(r);
    }
    case inspect:
        if (busy) return FALSE;
        Report();
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (a == WTS_SESSION_LOCK || a == WTS_CONSOLE_DISCONNECT || a == WTS_REMOTE_DISCONNECT) locked = true;
        else if (a == WTS_SESSION_UNLOCK || a == WTS_CONSOLE_CONNECT || a == WTS_REMOTE_CONNECT) locked = false;
        if (!locked) CheckDaily(true);
        Refresh();
        return 0;
    case WM_POWERBROADCAST: {
        const bool wasBlocked=batteryBlocked;
        if (a == PBT_APMSUSPEND) suspended = true;
        else if (a == PBT_APMRESUMEAUTOMATIC || a == PBT_APMRESUMESUSPEND) {
            suspended=false;
            ReadPowerSource();
        } else if (a==PBT_APMPOWERSTATUSCHANGE) {
            // Fallback for systems where dedicated AC/DC notification failed.
            if (!pauseOnBattery || powerSource) return TRUE;
            ReadPowerSource();
            if (wasBlocked==batteryBlocked) return TRUE;
        } else if (a == PBT_POWERSETTINGCHANGE && b) {
            auto change = reinterpret_cast<POWERBROADCAST_SETTING*>(b);
            if (change->DataLength!=sizeof(DWORD)) return TRUE;
            DWORD value;
            CopyMemory(&value,change->Data,sizeof(value));
            if (change->PowerSetting==GUID_SESSION_DISPLAY_STATUS) off=!value;
            else if (change->PowerSetting==GUID_ACDC_POWER_SOURCE) {
                if (!pauseOnBattery || value>PoHot) return TRUE;
                batteryBlocked=value==PoDc;
                if (wasBlocked==batteryBlocked) return TRUE;
            } else return TRUE;
        }
        if (wasBlocked!=batteryBlocked) {
            if (watching) Tray(NIM_MODIFY);
            SyncPlayback();
        }
        if (!off && !suspended) CheckDaily(true);
        Refresh();
        return TRUE;
    }
    case WM_TIMECHANGE:
        CheckDaily(true);
        return 0;
    case WM_DISPLAYCHANGE:
        previous.Clear();
        [[fallthrough]];
    case WM_SETTINGCHANGE:
    case retry:
        SetTimer(w,retryTimer,400,nullptr);
        return 0;
    case WM_TIMER:
        KillTimer(w,a);
        if (a == update::timer) {
            bool installing=update::Get().state==update::State::Downloading;
            update::Tick();
            if (installing && !SettingsOpen()) SettingsClosed();
        }
        if (a == dailyTimer) CheckDaily(true);
        if (a == refreshTimer) { pending = false; Refresh(); }
        if (a == retryTimer) {
            if (busy || choosing) SetTimer(w,retryTimer,400,nullptr);
            else { Refresh(true); CheckDaily(true); }
        }
        return 0;
    case failure:
        for (auto& slot : slots) if (slot.window && slot.window == reinterpret_cast<HWND>(b)) {
            Failed(slot,(HRESULT)a);
            UpdateInput();
            TrackCoverage(Any());
            break;
        }
        return 0;
    case WM_INPUT:
        if (!busy && input) RawMouse(reinterpret_cast<HRAWINPUT>(b));
        break;
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w,msg,a,b);
}

void Print(const wchar_t* value) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output && output != INVALID_HANDLE_VALUE) {
        char utf8[16384];
        int n = WideCharToMultiByte(CP_UTF8,0,value,-1,utf8,sizeof(utf8),nullptr,nullptr);
        DWORD written;
        if (n && WriteFile(output,utf8,n-1,&written,nullptr)) return;
    }
    MessageBoxW(nullptr,value,L"WispWall",MB_OK);
}

bool Parse(int argc, wchar_t** argv, Request& r) {
    bool monitor = false;
    for (int i=1; i<argc; ++i) {
        auto arg = argv[i];
        if (!lstrcmpW(arg,L"--all")) { r.monitor = 0; monitor = true; }
        else if (!lstrcmpW(arg,L"--audio")) r.options.audio = true;
        else if (!lstrcmpW(arg,L"--global-pause")) r.globalPause = true;
        else if (!lstrcmpW(arg,L"--monitor") || !lstrcmpW(arg,L"--fps") ||
                 !lstrcmpW(arg,L"--scale") || !lstrcmpW(arg,L"--input-hz")) {
            if (++i == argc) return false;
            wchar_t* end;
            auto n = wcstoul(argv[i],&end,10);
            if (*end || !n || n > 240) return false;
            if (!lstrcmpW(arg,L"--monitor")) { r.monitor = n; monitor = true; }
            else if (!lstrcmpW(arg,L"--fps")) r.options.fps = n;
            else if (!lstrcmpW(arg,L"--scale")) r.options.scale = n;
            else r.options.inputHz = n;
        } else if (r.action != Action::Settings) return false;
        else if (!lstrcmpW(arg,L"--pause")) r.action = Action::Pause;
        else if (!lstrcmpW(arg,L"--resume")) r.action = Action::Resume;
        else if (!lstrcmpW(arg,L"--restore") && argc==2) r.action = Action::Restore;
        else if (!lstrcmpW(arg,L"--stop")) r.action = Action::Stop;
        else if (!lstrcmpW(arg,L"--status")) r.action = Action::Status;
        else if (*arg != L'-') {
            r.action = Action::Play;
            if (*arg == L':') {
                if (FAILED(StringCchCopyW(r.path,ARRAYSIZE(r.path),arg))) return false;
            } else {
                DWORD n = GetFullPathNameW(arg,ARRAYSIZE(r.path),r.path,nullptr);
                if (!n || n >= ARRAYSIZE(r.path)) return false;
            }
        } else return false;
    }
    if (r.action == Action::Stop && !monitor) r.monitor = 0;
    return (r.action != Action::Settings || argc == 1) &&
           (!monitor || r.action == Action::Play || r.action == Action::Stop);
}

int Forward(HWND w, Request& r) {
    DWORD_PTR result = 0;
    if (r.action == Action::Status) {
        wchar_t status[4096];
        if (!SendMessageTimeoutW(w,inspect,0,0,SMTO_ABORTIFHUNG,2000,&result) || !result ||
            !GetWindowTextW(w,status,ARRAYSIZE(status))) return 1;
        Print(status);
        return 0;
    }
    COPYDATASTRUCT data{1,sizeof(r),&r};
    return SendMessageTimeoutW(w,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&data),
                               SMTO_ABORTIFHUNG,10000,&result) && result ? 0 : 1;
}

int Run(Request& r,const wchar_t* handoff) {
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = Surface;
    wc.lpszClassName = wallClass;
    if (!RegisterClassW(&wc)) return 1;
    wc.lpfnWndProc = Control;
    wc.lpszClassName = controlClass;
    if (!RegisterClassW(&wc)) return 1;
    taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    control = CreateWindowExW(WS_EX_TOOLWINDOW,controlClass,L"",WS_POPUP,0,0,0,0,
                              nullptr,nullptr,instance,nullptr);
    if (!control) return 1;
    // Only acknowledge a replacement once the new host has initialized COM
    // and successfully registered and created its control window.
    std::unique_ptr<update::Desktop> resume;
    if (handoff) {
        resume.reset(new(std::nothrow) update::Desktop);
        if (!resume || !update::TakeOver(handoff,single,*resume)) {
            DestroyWindow(control);
            return 1;
        }
    }
    update::Start(control);
    LoadBatteryPolicy();
    EnumDisplayMonitors(nullptr,nullptr,Collect,0);
    schedule=daily::Read();
    if (DailyEnabled()) {
        Watch();
        if (!ArmDaily()) Tray(NIM_MODIFY,L"无法设置每日随机计时器。");
    }
    if (resume) {
        manual=resume->paused!=FALSE;
        global=resume->global!=FALSE;
        RestoreDesktop(resume->rows,resume->count,resume->visible!=FALSE);
        resume.reset();
    } else if (r.action==Action::Restore) {
        login::Saved rows[limit]{};
        unsigned n=login::Read(rows,limit);
        RestoreDesktop(rows,n);
    } else {
        if (!Dispatch(r)) return 1;
        CheckDaily(false);
    }
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0) > 0) {
        if (FilterSettings(&msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    shuttingDown = true;
    KillTimer(control,update::timer);
    KillTimer(control,dailyTimer);
    CloseSettings();
    TrackCoverage(false);
    if (power) UnregisterPowerSettingNotification(power);
    ConfigureBattery(false);
    if (watching) {
        WTSUnRegisterSessionNotification(control);
        Tray(NIM_DELETE);
    }
    for (auto& slot : slots) slot.Clear();
    UpdateInput();
    DestroyWindow(control);
    return (int)msg.wParam;
}
} // namespace

int WINAPI wWinMain(HINSTANCE module,HINSTANCE,LPWSTR,int) {
    instance = module;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(),&argc);
    Request r;
    if (argv && argc==3 && !wcscmp(argv[1],L"--updated")) {
        if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
        int result=Run(r,argv[2]);
        LocalFree(argv);
        RoUninitialize();
        if (single) CloseHandle(single);
        return result;
    }
    if (!argv || !Parse(argc,argv,r)) {
        Print(L"WispWall.exe [文件路径 | :pendulum | :turbulence | :starlight | :aurora | :elements | :matrix | :sunset]\r\n"
              L"[--monitor N | --all] [--fps 1..240] [--scale 25..100] [--input-hz 1..120]\r\n"
              L"[--global-pause] [--audio]\r\n\r\n"
              L"WispWall.exe --status | --pause | --resume | --restore | --stop [--monitor N]\r\n");
        return argc == 2 && !lstrcmpW(argv[1],L"--help") ? 0 : 2;
    }
    LocalFree(argv);
    single = CreateMutexW(nullptr,FALSE,L"Local\\WispWall.Instance.1");
    if (!single) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (r.action==Action::Restore) return 0;
        for (int i=0; i<40; ++i) {
            if (auto existing = FindWindowW(controlClass,nullptr)) return Forward(existing,r);
            Sleep(25);
        }
        return 1;
    }
    if (r.action == Action::Status) { Print(L"stopped\r\n"); return 0; }
    if (r.action==Action::Restore) { if(!StartsAtLogin()) return 0; }
    else if (r.action != Action::Play && r.action != Action::Settings) return 0;
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    int result = Run(r,nullptr);
    RoUninitialize();
    CloseHandle(single);
    return result;
}
