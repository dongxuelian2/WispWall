#pragma once

#include "library.h"
#include "renderer.h"
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <cwchar>

// The daily choice is independent of the Windows Run entry and its restore
// snapshot. A missing or invalid value means opt-out.
namespace daily {
constexpr wchar_t key[]=L"Software\\WispWall", name[]=L"Daily1";
constexpr unsigned monitors=32;

inline DWORD Date(const SYSTEMTIME& t) {
    return DWORD(t.wYear)*10000 + t.wMonth*100 + t.wDay;
}
inline DWORD Today() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return Date(t);
}
struct State {
    DWORD monitor=1, date=0;
    wchar_t last[1024]{}; // comparison only, never used as a playback source

    bool Due(DWORD today, unsigned connected, bool blocked) const {
        return date && date<today && connected && monitor<=connected && !blocked;
    }
};
inline bool Valid(const State& s) {
    SYSTEMTIME t{};
    t.wYear=WORD(s.date/10000);
    t.wMonth=WORD(s.date/100%100);
    t.wDay=WORD(s.date%100);
    FILETIME converted{};
    return s.monitor<=monitors && !s.last[ARRAYSIZE(s.last)-1] &&
           Date(t)==s.date && SystemTimeToFileTime(&t,&converted);
}
inline State Read(HKEY user=HKEY_CURRENT_USER) {
    State s;
    DWORD bytes=sizeof(s);
    if (RegGetValueW(user,key,name,RRF_RT_REG_BINARY,nullptr,&s,&bytes)!=ERROR_SUCCESS ||
        bytes!=sizeof(s) || !Valid(s)) return {};
    return s;
}
inline bool Write(const State& s,HKEY user=HKEY_CURRENT_USER) {
    if (!s.date) {
        auto err=RegDeleteKeyValueW(user,key,name);
        return err==ERROR_SUCCESS || err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND;
    }
    return Valid(s) && RegSetKeyValueW(user,key,name,REG_BINARY,&s,sizeof(s))==ERROR_SUCCESS;
}

inline ULONGLONG Ticks(const SYSTEMTIME& t) {
    FILETIME f{};
    if (!SystemTimeToFileTime(&t,&f)) return 0;
    return (ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime;
}
// Calculate tomorrow's civil midnight, then convert back to UTC. A day
// spanning a daylight saving change may be 23 or 25 hours long.
inline UINT UntilMidnight(const SYSTEMTIME& utc,const TIME_ZONE_INFORMATION* zone=nullptr) {
    constexpr ULONGLONG day=864000000000ULL;
    SYSTEMTIME local{},midnight{},deadline{};
    if (!SystemTimeToTzSpecificLocalTime(zone,&utc,&local)) local=utc;
    const auto localTicks=Ticks(local);
    const auto next=localTicks-localTicks%day+day;
    FILETIME file{DWORD(next),DWORD(next>>32)};
    ULONGLONG delta=next-localTicks;
    if (FileTimeToSystemTime(&file,&midnight) &&
        TzSpecificLocalTimeToSystemTime(zone,&midnight,&deadline)) {
        auto end=Ticks(deadline), now=Ticks(utc);
        if (end>now && end-now<2*day) delta=end-now;
    }
    return UINT(delta/10000)+100; // keep low-resolution timers on the new date
}

inline bool Eligible(const Source& s) {
    if (s.path[0]==L':') return false;
    return s.kind==Kind::Image || s.kind==Kind::Animation || s.kind==Kind::Video;
}
// Same roots as online_fetch.cpp, without creating a folder, testing write
// access or enumerating its contents. Only direct library entries count.
struct Folders {
    wchar_t portable[MAX_PATH]{}, pictures[MAX_PATH]{};
    void Locate() {
        DWORD n=GetModuleFileNameW(nullptr,portable,MAX_PATH);
        if (!n || n>=MAX_PATH || !PathRemoveFileSpecW(portable) ||
            !PathAppendW(portable,L"wallpapers")) portable[0]=0;
        if (FAILED(SHGetFolderPathW(nullptr,CSIDL_MYPICTURES,nullptr,SHGFP_TYPE_CURRENT,pictures)) ||
            !PathAppendW(pictures,L"WispWall")) pictures[0]=0;
    }
    static bool Contains(const wchar_t* dir,const wchar_t* file) {
        size_t n=wcslen(dir);
        if (n<3 || n>MAX_PATH-120 || dir[1]!=L':' || dir[2]!=L'\\' ||
            _wcsnicmp(dir,file,n) || file[n]!=L'\\') return false;
        auto leaf=file+n+1;
        return *leaf && !wcspbrk(leaf,L"\\/:*?\"<>|") && wcscmp(leaf,L".") && wcscmp(leaf,L"..");
    }
    bool Matches(const Source& s) const {
        return Eligible(s) && (Contains(portable,s.path) || Contains(pictures,s.path));
    }
    // A download folder could have been replaced with a junction or moved
    // onto a disconnected mapped drive since the catalog was saved.
    static bool Local(const wchar_t* dir) {
        if (!*dir || dir[1]!=L':' || dir[2]!=L'\\') return false;
        wchar_t copy[MAX_PATH]{dir[0],L':',L'\\',0};
        auto drive=GetDriveTypeW(copy);
        if (drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return false;
        lstrcpynW(copy,dir,MAX_PATH);
        for (auto p=copy+3;; ++p) {
            if (*p && *p!=L'\\') continue;
            wchar_t next=*p;
            *p=0;
            DWORD attr=GetFileAttributesW(copy);
            if (attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
            if (!next) return true;
            *p=next;
        }
    }
};
inline bool Same(const Source& a,const Source& b) {
    return a.kind==b.kind && CompareStringOrdinal(a.path,-1,b.path,-1,TRUE)==CSTR_EQUAL;
}
inline bool SameOptions(const Options& a,const Options& b) {
    return a.fps==b.fps && a.scale==b.scale && a.inputHz==b.inputHz && a.audio==b.audio;
}

// Shuffle indices without replacement. Only resolve candidates until one
// actually works, avoiding a scan of hundreds of media files at midnight.
struct Pool {
    const Library& library;
    const Folders& folders;
    BYTE rank[Library::limit]{};
    void Avoid(const wchar_t* path, BYTE priority=2) {
        int i=library.Find(path);
        if (i>=0 && rank[i]<priority) rank[i]=priority;
    }
    template<typename Apply>
    bool Pick(unsigned seed, Apply apply) const {
        if (!seed) seed=0x31415927;
        WORD order[Library::limit];
        auto available=folders;
        if (!Folders::Local(available.portable)) available.portable[0]=0;
        if (!Folders::Local(available.pictures)) available.pictures[0]=0;
        for (int level=0; level<=2; ++level) {
            unsigned n=0;
            for (int i=0; i<library.count; ++i)
                if (rank[i]==level && available.Matches(library.items[i])) order[n++]=WORD(i);
            while (n) {
                seed^=seed<<13;
                seed^=seed>>17;
                seed^=seed<<5;
                const unsigned pos=seed%n;
                auto& saved=library.items[order[pos]];
                order[pos]=order[--n];
                const DWORD flags=GetFileAttributesW(saved.path);
                if (flags==INVALID_FILE_ATTRIBUTES || flags&(FILE_ATTRIBUTE_DIRECTORY|
                    FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|
                    FILE_ATTRIBUTE_RECALL_ON_OPEN|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) continue;
                Source checked;
                // A file may have disappeared, been replaced, or become a
                // package directory since it was added to the library.
                if (ResolveSource(saved.path,checked) || checked.kind!=saved.kind ||
                    CompareStringOrdinal(saved.path,-1,checked.path,-1,TRUE)!=CSTR_EQUAL) continue;
                if (apply(checked)) return true;
            }
        }
        return false;
    }
};
} // namespace daily
