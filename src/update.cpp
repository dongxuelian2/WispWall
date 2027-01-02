#include "update.h"
#include "update_feed.h"
#include "update_install.h"
#include "ui.h"
#include <roapi.h>
#include <strsafe.h>

namespace update {
namespace {
constexpr DWORD hour=3600000,day=24*hour;
constexpr wchar_t opt[]=L"AutoUpdateCheck",record[]=L"UpdateCheck1";
struct Cache {
    ULONGLONG time;
    DWORD delay;
    wchar_t version[40];
} cache;
Status status{State::Idle,true,{}};
HWND owner;
HANDLE worker;
struct Task {
    wchar_t requested[40];
    Release release;
    bool checked;
    HANDLE executable;
} task;

ULONGLONG Now() {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return (ULONGLONG(t.dwHighDateTime)<<32 | t.dwLowDateTime)/10000;
}
DWORD Delay(ULONGLONG now) {
    if (cache.time>now || now-cache.time>=cache.delay) return 0;
    return cache.delay-DWORD(now-cache.time);
}
void Schedule() {
    KillTimer(owner,timer);
    if (worker) SetTimer(owner,timer,200,nullptr);
    else if (status.automatic) {
        DWORD delay=Delay(Now());
        SetTimer(owner,timer,delay?delay:8000,nullptr);
    }
}
void Save(bool success) {
    cache.time=Now();
    cache.delay=success ? day : hour;
    if (success) StringCchCopyW(cache.version,40,task.release.version);
    RegSetKeyValueW(HKEY_CURRENT_USER,login::stateKey,record,REG_BINARY,&cache,sizeof(cache));
}

DWORD WINAPI Work(void*) {
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    // Cached data is only for display. Always get fresh package metadata
    // before installing, and require the exact version the user approved.
    task.checked=Latest(task.release);
    if (task.checked && *task.requested && !wcscmp(task.release.version,task.requested) &&
        Newer(task.release.version,WISP_VERSION)) {
        if (HANDLE archive=Temporary()) {
            if (Download(task.release,archive)) task.executable=UnpackVerified(archive);
            CloseHandle(archive);
        }
    }
    RoUninitialize();
    return 0;
}
void Begin(bool install) {
    if (!owner || worker) return;
    task={};
    if (install) StringCchCopyW(task.requested,40,status.version);
    worker=CreateThread(nullptr,0,Work,nullptr,0,nullptr);
    if (worker) status.state=install ? State::Downloading : State::Checking;
    else {
        Save(false);
        status.state=install ? State::InstallFailed : State::Failed;
    }
    Schedule();
    SyncUpdates();
}
} // namespace

void Start(HWND window) {
    owner=window;
    DWORD enabled=1,n=sizeof(enabled);
    status.automatic=RegGetValueW(HKEY_CURRENT_USER,login::stateKey,opt,RRF_RT_REG_DWORD,
                                 nullptr,&enabled,&n)!=ERROR_SUCCESS || enabled!=0;
    n=sizeof(cache);
    if (RegGetValueW(HKEY_CURRENT_USER,login::stateKey,record,RRF_RT_REG_BINARY,
                     nullptr,&cache,&n)!=ERROR_SUCCESS || n!=sizeof(cache) ||
        (cache.delay!=hour && cache.delay!=day) || cache.version[39]) cache={};
    if (Newer(cache.version,WISP_VERSION)) {
        StringCchCopyW(status.version,40,cache.version);
        status.state=State::Available;
    } else if (cache.delay==day && Delay(Now()) && !wcscmp(cache.version,WISP_VERSION))
        status.state=State::Current;
    Schedule();
}
const Status& Get() { return status; }
bool SetAutomatic(bool enabled) {
    DWORD value=enabled;
    if (RegSetKeyValueW(HKEY_CURRENT_USER,login::stateKey,opt,REG_DWORD,
                        &value,sizeof(value))!=ERROR_SUCCESS) return false;
    status.automatic=enabled;
    Schedule();
    SyncUpdates();
    return true;
}
void Check() { Begin(false); }
void Install() {
    if (status.state==State::Available || status.state==State::InstallFailed) Begin(true);
}

void Tick() {
    if (!worker) {
        if (status.automatic && !Delay(Now())) Check();
        else Schedule();
        return;
    }
    if (WaitForSingleObject(worker,0)!=WAIT_OBJECT_0) { Schedule(); return; }
    CloseHandle(worker);
    worker=nullptr;
    Save(task.checked);
    bool install=*task.requested!=0;
    if (!task.checked) {
        status.state=install ? State::InstallFailed :
                     Newer(status.version,WISP_VERSION) ? State::Available : State::Failed;
    } else if (!Newer(cache.version,WISP_VERSION)) {
        status.state=State::Current;
        *status.version=0;
    } else {
        StringCchCopyW(status.version,40,cache.version);
        status.state=install && !wcscmp(status.version,task.requested) ?
                     State::InstallFailed : State::Available;
    }
    if (task.executable) {
        bool started=RestartForUpdate(task.executable);
        CloseHandle(task.executable);
        task.executable=nullptr;
        if (started) return;
    }
    Schedule();
    SyncUpdates();
}
} // namespace update
