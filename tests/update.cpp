// Exercise the real worker and check schedule without touching HKCU or the network.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "update.h"
#include "update_feed.h"
#include "update_install.h"
#include "ui.h"
#include <cassert>
#include <cstring>

namespace mock {
DWORD enabled=1,interval;
BYTE saved[128];
DWORD length;
bool failWrite;
LONG Read(HKEY,LPCWSTR,LPCWSTR,DWORD flags,DWORD*,void* data,DWORD* n) {
    if (flags==RRF_RT_REG_DWORD) memcpy(data,&enabled,sizeof(enabled));
    else {
        if (!length || *n<length) return ERROR_FILE_NOT_FOUND;
        memcpy(data,saved,length);
        *n=length;
    }
    return ERROR_SUCCESS;
}
LONG Write(HKEY,LPCWSTR,LPCWSTR,DWORD type,const void* data,DWORD n) {
    if (failWrite) return ERROR_ACCESS_DENIED;
    if (type==REG_DWORD) memcpy(&enabled,data,n);
    else { assert(n<=sizeof(saved)); memcpy(saved,data,n); length=n; }
    return ERROR_SUCCESS;
}
UINT_PTR Arm(HWND,UINT_PTR timer,UINT when,TIMERPROC) { interval=when;return timer; }
BOOL Disarm(HWND,UINT_PTR) { interval=0;return TRUE; }
int checks,downloads,restarts;
const wchar_t* next=L"1.2.3";
bool verified;
}
#define RegGetValueW mock::Read
#define RegSetKeyValueW mock::Write
#define SetTimer mock::Arm
#define KillTimer mock::Disarm
#include "../src/update.cpp"

void SyncUpdates(){}
bool RestartForUpdate(HANDLE) { ++mock::restarts;return false; }
namespace update {
bool Newer(const wchar_t* v,const wchar_t* current) { return *v && wcscmp(v,current); }
bool Latest(Release& r) {
    ++mock::checks;
    return mock::next && SUCCEEDED(StringCchCopyW(r.version,40,mock::next));
}
HANDLE Temporary() { return CreateEventW(nullptr,TRUE,FALSE,nullptr); }
bool Download(const Release&,HANDLE) { ++mock::downloads;return mock::verified; }
HANDLE UnpackVerified(HANDLE) { return Temporary(); }
void Finish() {
    assert(worker && WaitForSingleObject(worker,3000)==WAIT_OBJECT_0);
    Tick();
    assert(!worker);
}
}

int main() {
    using namespace update;
    using namespace mock;
    HWND window=HWND(1);
    Start(window);
    assert(Get().automatic && interval==8000);
    Tick();
    assert(Get().state==State::Checking);
    Check();
    Finish();
    assert(checks==1 && downloads==0 && Get().state==State::Available && interval>23*hour);
    status={};
    Start(window);
    Tick();
    assert(!worker && !wcscmp(Get().version,L"1.2.3"));
    assert(Delay(cache.time-1)==0 && Delay(cache.time+day)==0);
    failWrite=true;
    assert(!SetAutomatic(false) && Get().automatic);
    failWrite=false;
    assert(SetAutomatic(false) && !interval);
    Start(window);
    Tick();
    assert(!worker && !interval && !Get().automatic);
    next=L"1.2.4"; // version changed during confirmation
    Install();
    Finish();
    assert(!downloads && !restarts && !wcscmp(Get().version,next));
    Install();
    Finish();
    assert(downloads==1 && !restarts && Get().state==State::InstallFailed);
    verified=true;
    Install();
    Finish();
    assert(downloads==2 && restarts==1 && Get().state==State::InstallFailed);
    next=WISP_VERSION;
    Check();
    Finish();
    assert(Get().state==State::Current && !*Get().version && !interval);
    next=nullptr;
    Check();
    Finish();
    assert(Get().state==State::Failed && SetAutomatic(true) && interval<=hour && interval>0);
}
