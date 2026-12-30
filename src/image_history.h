#pragma once
#include <windows.h>
#include <strsafe.h>
#include <memory>
#include <new>
#include <cwchar>

// Static images survive the host process. Each display has one independent
// record, containing the desktop before WispWall and the last image it set.
namespace image_history {
constexpr wchar_t key[]=L"Software\\WispWall\\ImageHistory1";
struct Record {
    wchar_t original[1024], applied[1024];
};

inline bool Same(const wchar_t* a,const wchar_t* b) {
    return CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;
}

struct DesktopPath {
    LPWSTR value=nullptr;
    bool Read(unsigned monitor) { return SUCCEEDED(DesktopImage(monitor,nullptr,&value)); }
    ~DesktopPath() { CoTaskMemFree(value); }
};

struct Change {
    wchar_t device[128];
    Record before;
    unsigned monitor;

    bool Read(unsigned i) {
        monitor=i;
        // Prefer the monitor interface name; primary-screen order and DISPLAYn
        // numbering can both change after a dock or monitor is reconnected.
        const auto name=screens[i-1].device;
        DISPLAY_DEVICEW display{};
        display.cb=sizeof(display);
        bool physical=EnumDisplayDevicesW(name,0,&display,EDD_GET_DEVICE_INTERFACE_NAME) &&
                      display.DeviceID[0];
        if(!*name || FAILED(StringCchCopyW(device,ARRAYSIZE(device),physical?display.DeviceID:name)))
            return false;
        DWORD bytes=sizeof(before);
        LSTATUS result=RegGetValueW(HKEY_CURRENT_USER,key,device,RRF_RT_REG_BINARY,nullptr,&before,&bytes);
        if(result!=ERROR_SUCCESS && result!=ERROR_FILE_NOT_FOUND && result!=ERROR_PATH_NOT_FOUND &&
           result!=ERROR_MORE_DATA && result!=ERROR_UNSUPPORTED_TYPE) return false;
        if(result!=ERROR_SUCCESS || bytes!=sizeof(before) ||
           before.original[ARRAYSIZE(before.original)-1] || before.applied[ARRAYSIZE(before.applied)-1])
            before={};
        return true;
    }
    bool Write(const Record& entry) const {
        if(*entry.applied)
            return RegSetKeyValueW(HKEY_CURRENT_USER,key,device,REG_BINARY,&entry,sizeof(entry))==ERROR_SUCCESS;
        auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,key,device);
        return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND;
    }
};

// Exists only between snapshotting and SetWallpaper returning. On a setup
// failure the previous ownership records remain usable, including A -> B.
inline std::unique_ptr<Change[]> priorImages;
inline unsigned staged=0;

inline bool Available(const wchar_t* path) {
    if(!*path || path[1]!=L':' || path[2]!=L'\\' || std::wcspbrk(path+2,L":*?\"<>|")) return false;
    const wchar_t root[]={path[0],L':',L'\\',0};
    if(GetDriveTypeW(root)==DRIVE_REMOTE) return false;
    DWORD attributes=GetFileAttributesW(path);
    return attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_DEVICE));
}
} // namespace image_history

static bool FinishImage(HRESULT result,bool attempted=true) {
    using namespace image_history;
    if(FAILED(result)) {
        while(staged) {
            auto& row=priorImages[--staged];
            // An all-screen SetWallpaper may have changed only some displays.
            // Keep the new snapshot where the new picture really is visible.
            Change active{};
            DesktopPath now;
            if(attempted && row.monitor<=count && active.Read(row.monitor) &&
               Same(row.device,active.device) && now.Read(row.monitor) && now.value &&
               Same(now.value,active.before.applied)) continue;
            row.Write(row.before);
        }
    }
    staged=0;
    priorImages.reset();
    return SUCCEEDED(result);
}

static bool RememberImage(unsigned monitor,const wchar_t* next) {
    using namespace image_history;
    if(priorImages || !count || monitor>count || !next || !*next) return false;
    unsigned connected=count;
    priorImages.reset(new(std::nothrow) Change[monitor ? 1 : connected]{});
    if(!priorImages) return false;
    for(unsigned i=1;i<=connected;++i) {
        if(monitor && monitor!=i) continue;
        auto& row=priorImages[staged];
        DesktopPath desktop;
        if(!row.Read(i) || !desktop.Read(i) || count!=connected) return FinishImage(E_FAIL,false);
        auto current=desktop.value?desktop.value:L"";
        auto original=*row.before.applied && Same(current,row.before.applied) ? row.before.original : current;
        Record saved{};
        if(FAILED(StringCchCopyW(saved.original,ARRAYSIZE(saved.original),original)) ||
           FAILED(StringCchCopyW(saved.applied,ARRAYSIZE(saved.applied),next)) ||
           !row.Write(saved)) return FinishImage(E_FAIL,false);
        ++staged;
    }
    return true;
}

static bool RestoreImages(unsigned monitor,const wchar_t* expected) {
    using namespace image_history;
    if(priorImages || !count || monitor>count) return false;
    unsigned connected=count,n=0;
    std::unique_ptr<Change[]> targets(new(std::nothrow) Change[monitor ? 1 : connected]{});
    if(!targets) return false;
    // Validate all original files before touching any display. A missing drive
    // should not leave an all-screen selection only half restored.
    for(unsigned i=1;i<=connected;++i) {
        if(monitor && monitor!=i) continue;
        auto& row=targets[n];
        if(!row.Read(i)) return false;
        const auto& saved=row.before;
        if(expected && (!*saved.applied || !Same(expected,saved.applied))) return false;
        if(!*saved.applied) continue;
        if(!Same(saved.original,saved.applied) && !Available(saved.original)) return false;
        ++n;
    }
    bool restored=false;
    for(unsigned i=0;i<n;++i) {
        auto& row=targets[i];
        const auto& saved=row.before;
        DesktopPath desktop;
        if(count!=connected || !desktop.Read(row.monitor) || count!=connected) return false;
        if(!desktop.value || !Same(desktop.value,saved.applied)) {
            // Another app or Windows took ownership. Never revert it, even if
            // the earlier image is manually selected again later.
            row.Write({});
            continue;
        }
        if(!Same(saved.original,saved.applied) && FAILED(DesktopImage(row.monitor,saved.original)))
            return false; // Retain the snapshot so a temporary write error can be retried.
        row.Write({});
        restored=true;
    }
    return restored;
}
