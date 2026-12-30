// In-memory doubles only. Never open the user's registry or change a desktop.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <windows.h>
#include <strsafe.h>
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static unsigned count=2, writes=0,failRead=0,failSet=0;
static struct Screen {const wchar_t* device;} screens[]={{L"DISPLAY1"},{L"DISPLAY2"}};
static std::wstring panel[]={L"panel-left",L"panel-right"};
static std::wstring wallpaper[]={L"C:\\original.jpg",L"D:\\other.png"};
static std::wstring missing,denyWrite;
static std::map<std::wstring,std::vector<BYTE>> registry;

static HRESULT DesktopImage(unsigned i,const wchar_t* set,LPWSTR* current=nullptr) {
    assert(i && i<=count);
    auto& path=wallpaper[i-1];
    if(current) {
        if(i==failRead) return E_FAIL;
        auto bytes=(path.size()+1)*sizeof(wchar_t);
        *current=static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        assert(*current);
        std::memcpy(*current,path.c_str(),bytes);
        return S_OK;
    }
    assert(set && *set);
    if(i==failSet) return E_FAIL;
    path=set;
    ++writes;
    return S_OK;
}
static BOOL Display(const wchar_t* name,DWORD,DISPLAY_DEVICEW* out,DWORD) {
    unsigned index=!lstrcmpW(name,screens[0].device)?0:1;
    return SUCCEEDED(StringCchCopyW(out->DeviceID,ARRAYSIZE(out->DeviceID),panel[index].c_str()));
}
static LSTATUS ReadValue(HKEY,LPCWSTR,LPCWSTR value,DWORD,DWORD*,void* out,DWORD* bytes) {
    auto it=registry.find(value);
    if(it==registry.end()) return ERROR_FILE_NOT_FOUND;
    if(it->second.size()>*bytes) return ERROR_MORE_DATA;
    *bytes=DWORD(it->second.size());
    std::memcpy(out,it->second.data(),*bytes);
    return ERROR_SUCCESS;
}
static LSTATUS WriteValue(HKEY,LPCWSTR,LPCWSTR value,DWORD,const void* data,DWORD bytes) {
    if(value==denyWrite) return ERROR_ACCESS_DENIED;
    auto p=static_cast<const BYTE*>(data);
    registry[value].assign(p,p+bytes);
    return ERROR_SUCCESS;
}
static LSTATUS RemoveValue(HKEY,LPCWSTR,LPCWSTR value) {
    return registry.erase(value)?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;
}
static DWORD Attributes(LPCWSTR path) {
    return missing==path ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_NORMAL;
}
#define EnumDisplayDevicesW Display
#define RegGetValueW ReadValue
#define RegSetKeyValueW WriteValue
#define RegDeleteKeyValueW RemoveValue
#define GetDriveTypeW(path) ((void)(path),DRIVE_FIXED)
#define GetFileAttributesW Attributes
#include "../src/image_history.h"
#undef GetFileAttributesW
#undef GetDriveTypeW
#undef RegDeleteKeyValueW
#undef RegSetKeyValueW
#undef RegGetValueW
#undef EnumDisplayDevicesW

static void Apply(unsigned monitor,const wchar_t* path) {
    assert(RememberImage(monitor,path));
    for(unsigned i=1;i<=count;++i)
        if(!monitor || monitor==i) wallpaper[i-1]=path;
    assert(FinishImage(S_OK));
    assert(!image_history::priorImages && !image_history::staged);
}
int main() {
    constexpr auto a=L"C:\\A.jpg",b=L"C:\\B.jpg",external=L"C:\\outside.jpg";
    auto left=wallpaper[0],right=wallpaper[1];
    assert(!RestoreImages(0,nullptr) && !RememberImage(3,a));
    Apply(0,a); Apply(0,a); Apply(0,b);
    assert(!RestoreImages(1,a) && !writes);
    // Device order changed since the application exited.
    panel[0].swap(panel[1]);
    assert(RestoreImages(0,L"c:\\b.JPG") && writes==2);
    assert(wallpaper[0]==right && wallpaper[1]==left && registry.empty());

    Apply(0,a);
    wallpaper[0]=external;
    assert(RestoreImages(0,a));
    assert(wallpaper[0]==external && wallpaper[1]==left && registry.empty());
    wallpaper[0]=a;
    assert(!RestoreImages(1,nullptr));
    Apply(1,a);
    wallpaper[0]=external;
    Apply(1,b);
    assert(RestoreImages(1,nullptr) && wallpaper[0]==external);

    Apply(0,a);
    denyWrite=panel[1];
    assert(!RememberImage(0,b));
    denyWrite.clear();
    failRead=2;
    assert(!RememberImage(0,b));
    failRead=0;
    assert(RememberImage(0,b));
    assert(!FinishImage(E_FAIL));
    assert(RestoreImages(0,a) && wallpaper[0]==external && wallpaper[1]==left);

    // A partial all-monitor failure retains each monitor's actual owner.
    Apply(0,a);
    assert(RememberImage(0,b));
    wallpaper[0]=b;
    assert(!FinishImage(E_FAIL));
    assert(RestoreImages(1,b) && RestoreImages(2,a));
    assert(wallpaper[0]==external && wallpaper[1]==left);

    Apply(0,b);
    missing=left;
    assert(!RestoreImages(0,b) && wallpaper[0]==b && wallpaper[1]==b);
    missing.clear();
    assert(RestoreImages(0,b) && wallpaper[0]==external && wallpaper[1]==left);

    Apply(1,a);
    missing=external;
    assert(!RestoreImages(1,a) && wallpaper[0]==a);
    missing.clear();
    failSet=1;
    assert(!RestoreImages(1,a) && wallpaper[0]==a);
    failSet=0;
    assert(RestoreImages(1,a) && wallpaper[0]==external);

    wallpaper[0].clear();
    Apply(1,b);
    assert(!RestoreImages(1,b) && wallpaper[0]==b);
    registry[panel[0]].assign(8,0xFF);
    assert(!RestoreImages(1,nullptr) && wallpaper[0]==b);
    registry[panel[0]].assign(sizeof(image_history::Record),0xFF);
    assert(!RestoreImages(1,nullptr) && wallpaper[0]==b);
    return 0;
}
