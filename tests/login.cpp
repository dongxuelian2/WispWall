// Run registration is tested in a unique, disposable subtree only.
// The injected root never points to the actual Windows Run key.
#include "login.h"
#include <cstdio>
static bool Exercise(HKEY temp) {
    login::Saved wall{L"screen-1",L":pendulum",60,100,120,0,1}, restored{};
    if(login::Enabled(temp) || !login::Write(&wall,1,temp) || !login::Toggle(true,temp) ||
       !login::Enabled(temp) || login::Read(&restored,1,temp)!=1 || !login::Valid(restored) ||
       lstrcmpW(wall.device,restored.device) || lstrcmpW(wall.path,restored.path) ||
       restored.fps!=60 || restored.scale!=100 || restored.input!=120 || !restored.global) return false;
    restored.scale=101;
    if(login::Valid(restored)) return false;
    return login::Toggle(false,temp) && !login::Enabled(temp) && !login::Read(&restored,1,temp);
}
int main() {
    wchar_t name[128];
    StringCchPrintfW(name,128,L"Software\\WispWall-Login-Test-%lu-%llu",
                     GetCurrentProcessId(),GetTickCount64());
    HKEY temp;
    DWORD created;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,name,0,nullptr,0,KEY_ALL_ACCESS,nullptr,&temp,&created))
        return 2;
    if(created!=REG_CREATED_NEW_KEY) { RegCloseKey(temp);return 3; }
    bool ok=Exercise(temp);
    RegCloseKey(temp);
    if(RegDeleteTreeW(HKEY_CURRENT_USER,name)) return 4;
    std::printf("isolated startup registration, save, load, disable: %s\n",ok?"ok":"failed");
    return ok ? 0:1;
}
