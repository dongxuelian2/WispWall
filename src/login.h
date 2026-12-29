#pragma once
#include "renderer.h"
#include <strsafe.h>

// Keep the startup command constant. Wallpaper names are data, never part
// of the Run command line. The login snapshot contains only active displays.
namespace login {
constexpr wchar_t runKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t stateKey[]=L"Software\\WispWall";
constexpr wchar_t value[]=L"WispWall";
constexpr wchar_t stateName[]=L"LastDesktop1";
struct Saved {
    wchar_t device[CCHDEVICENAME],path[1024];
    DWORD fps,scale,input,audio,global;
};
inline bool Command(wchar_t (&line)[260]) {
    wchar_t exe[260];
    auto size=GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));
    return size && size<ARRAYSIZE(exe) && SUCCEEDED(StringCchPrintfW(line,260,L"\"%ls\" --restore",exe));
}
inline bool Enabled(HKEY user=HKEY_CURRENT_USER) {
    wchar_t old[260],line[260];
    DWORD bytes=sizeof(old);
    return Command(line) && RegGetValueW(user,runKey,value,RRF_RT_REG_SZ,nullptr,old,&bytes)==ERROR_SUCCESS &&
           !lstrcmpiW(line,old);
}
inline bool Toggle(bool on,HKEY user=HKEY_CURRENT_USER) {
    if(!on) {
        if(Enabled(user) && RegDeleteKeyValueW(user,runKey,value)!=ERROR_SUCCESS) return false;
        RegDeleteKeyValueW(user,stateKey,stateName);
        return true;
    }
    wchar_t line[260];
    if(!Command(line)) return false;
    return RegSetKeyValueW(user,runKey,value,REG_SZ,line,DWORD((lstrlenW(line)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
inline bool Write(const Saved* rows,unsigned n,HKEY user=HKEY_CURRENT_USER) {
    return RegSetKeyValueW(user,stateKey,stateName,REG_BINARY,rows,DWORD(n*sizeof(Saved)))==ERROR_SUCCESS;
}
inline unsigned Read(Saved* rows,unsigned capacity,HKEY user=HKEY_CURRENT_USER) {
    DWORD bytes=DWORD(capacity*sizeof(Saved));
    if(RegGetValueW(user,stateKey,stateName,RRF_RT_REG_BINARY,nullptr,rows,&bytes)!=ERROR_SUCCESS ||
       bytes%sizeof(Saved)) return 0;
    return bytes/sizeof(Saved);
}
inline bool Valid(const Saved& s) {
    return !s.device[CCHDEVICENAME-1] && *s.device && *s.path && !s.path[1023] &&
           (s.path[0]==L':' || (s.path[1]==L':' && s.path[2]==L'\\')) &&
           s.fps>=1 && s.fps<=240 && s.scale>=25 && s.scale<=100 &&
           s.input>=1 && s.input<=120 && s.global<=1 && s.audio<=1;
}
} // namespace login
