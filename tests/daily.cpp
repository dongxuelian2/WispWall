#ifdef NDEBUG
#undef NDEBUG
#endif
#include "daily.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <roapi.h>
#include <strsafe.h>

namespace {
void Calendar() {
    daily::State state;
    assert(!state.Due(20280101,1,false));
    state={0,20271231};
    assert(daily::Valid(state));
    assert(!state.Due(20271231,2,false));
    assert(!state.Due(20271230,2,false));
    assert(!state.Due(20280101,2,true));
    assert(!state.Due(20280101,0,false));
    assert(state.Due(20280101,2,false));
    assert(state.Due(20280110,2,false)); // a long sleep costs one change
    state.date=20280110;
    assert(!state.Due(20280110,2,false));
    state.monitor=2;
    assert(!state.Due(20280111,1,false));
    assert(state.Due(20280111,2,false));
    state.date=20280229;
    assert(daily::Valid(state));
    state.date=20290229;
    assert(!daily::Valid(state));
    state.date=20290101;
    state.monitor=daily::monitors+1;
    assert(!daily::Valid(state));

    TIME_ZONE_INFORMATION east{};
    east.Bias=300;
    east.DaylightBias=-60;
    east.DaylightDate={0,3,0,2,2,0,0,0};
    east.StandardDate={0,11,0,1,2,0,0,0};
    assert(daily::UntilMidnight({2025,3,0,9,5,0,0,0},&east)==23*3600000+100);
    assert(daily::UntilMidnight({2025,11,0,2,4,0,0,0},&east)==25*3600000+100);
    TIME_ZONE_INFORMATION china{};
    china.Bias=-480;
    assert(daily::UntilMidnight({2025,12,0,31,15,59,59,500},&china)==600);
    assert(daily::UntilMidnight({2025,12,0,31,16,0,0,0},&china)==24*3600000+100);
}
void Persistence() {
    // All writes stay below this disposable root, never the live settings.
    wchar_t key[120];
    StringCchPrintfW(key,ARRAYSIZE(key),L"Software\\WispWall-Daily-Test-%lu-%llu",
                     GetCurrentProcessId(),GetTickCount64());
    HKEY temp{};
    DWORD created{};
    assert(RegCreateKeyExW(HKEY_CURRENT_USER,key,0,nullptr,0,KEY_ALL_ACCESS,
                           nullptr,&temp,&created)==ERROR_SUCCESS);
    assert(created==REG_CREATED_NEW_KEY);
    assert(!daily::Read(temp).date);
    daily::State state{0,20270201,L"C:\\test\\a.mp4"};
    assert(daily::Write(state,temp));
    auto read=daily::Read(temp);
    assert(read.date==state.date && !read.monitor && !lstrcmpW(read.last,state.last));
    state.monitor=3;
    assert(daily::Write(state,temp) && daily::Read(temp).monitor==3);
    assert(RegSetKeyValueW(temp,daily::key,daily::name,REG_BINARY,&state,4)==ERROR_SUCCESS);
    assert(!daily::Read(temp).date);
    assert(daily::Write({},temp) && !daily::Read(temp).date);
    assert(daily::Write({},temp));
    RegCloseKey(temp);
    assert(RegDeleteTreeW(HKEY_CURRENT_USER,key)==ERROR_SUCCESS);
}
Source Entry(const wchar_t* dir,const wchar_t* name,Kind kind,const char* bytes=nullptr) {
    Source result{kind};
    assert(SUCCEEDED(StringCchPrintfW(result.path,ARRAYSIZE(result.path),L"%ls\\%ls",dir,name)));
    if (bytes) {
        HANDLE file=CreateFileW(result.path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(file!=INVALID_HANDLE_VALUE);
        DWORD n=0;
        assert(WriteFile(file,bytes,DWORD(lstrlenA(bytes)),&n,nullptr) && n==DWORD(lstrlenA(bytes)));
        CloseHandle(file);
    }
    return result;
}
void Selection() {
    wchar_t folder[MAX_PATH], temp[MAX_PATH];
    assert(GetCurrentDirectoryW(MAX_PATH,temp));
    assert(SUCCEEDED(StringCchPrintfW(folder,MAX_PATH,L"%ls\\WispWall-Day-%lu-%llu",
                     temp,GetCurrentProcessId(),GetTickCount64())));
    assert(CreateDirectoryW(folder,nullptr));
    daily::Folders roots;
    assert(SUCCEEDED(StringCchPrintfW(roots.portable,MAX_PATH,L"%ls\\wallpapers",folder)));
    assert(SUCCEEDED(StringCchPrintfW(roots.pictures,MAX_PATH,L"%ls\\WispWall",folder)));
    assert(CreateDirectoryW(roots.portable,nullptr) && CreateDirectoryW(roots.pictures,nullptr));
    auto a=Entry(roots.portable,L"video.mp4",Kind::Video,"0000ftypisom");
    auto b=Entry(roots.pictures,L"image.jpg",Kind::Image,"\xff\xd8\xffJPEG");
    auto c=Entry(roots.portable,L"anim.gif",Kind::Animation,"GIF89a123456789");
    auto removed=Entry(roots.portable,L"removed.jpg",Kind::Image,"\xff\xd8\xffJPEG");
    auto other=Entry(folder,L"manual.mp4",Kind::Video,"0000ftypisom");
    auto invalid=Entry(roots.pictures,L"invalid.mp4",Kind::Video,"bad header");
    auto offline=Entry(roots.portable,L"missing.mp4",Kind::Video);
    auto web=Entry(roots.portable,L"demo.html",Kind::Web,"<html></html>");
    auto shader=Entry(roots.portable,L"demo.hlsl",Kind::Scene,"void main(){}");
    assert(roots.Matches(a) && roots.Matches(b) && roots.Matches(c));
    assert(!roots.Matches(other) && !roots.Matches(web) && !roots.Matches(shader));
    assert(!roots.Matches(Entry(roots.portable,L"nested\\file.mp4",Kind::Video)));
    assert(!roots.Matches(Entry(folder,L"wallpapers-extra\\file.mp4",Kind::Video)));
    assert(!roots.Matches(Entry(roots.portable,L"..\\manual.mp4",Kind::Video)));
    auto library=std::make_unique<Library>();
    assert(library->Restore()>0);
    for (auto& item : {other,web,shader,invalid,offline,removed}) assert(library->Add(item)>=0);
    assert(library->Remove(library->Find(removed.path)));
    daily::Pool pool{*library,roots};
    auto any=[](const Source&) { return true; };
    assert(!pool.Pick(17,any)); // no fallback to presets, manual imports or files outside the catalog
    for (auto& item : {a,b,c}) assert(library->Add(item)>=0);
    auto db=Entry(folder,L"library.v2",Kind::None);
    assert(library->Save(db.path));
    library=std::make_unique<Library>();
    assert(library->Load(db.path));
    daily::Pool picks{*library,roots};
    for (unsigned seed=0; seed<80; ++seed) {
        int visits=0;
        assert(!picks.Pick(seed,[&](const Source& src) {
            assert(daily::Same(src,a) || daily::Same(src,b) || daily::Same(src,c));
            ++visits;
            return false; // failed decoding must fall through to the next candidate
        }));
        assert(visits==3);
    }
    picks.Avoid(a.path);
    picks.Avoid(b.path,1);
    auto first=[&](const Source& expected){
        assert(picks.Pick(55,[&](const Source& src){assert(daily::Same(src,expected));return true;}));
    };
    first(c);
    assert(DeleteFileW(c.path));
    first(b);
    assert(library->Remove(library->Find(b.path)));
    daily::Pool only{*library,roots};
    only.Avoid(a.path);
    assert(!only.Pick(3,[&](const Source& src){return !daily::Same(a,src);}));
    for (auto& item : {a,b,removed,other,invalid,web,shader,db}) assert(DeleteFileW(item.path));
    assert(RemoveDirectoryW(roots.portable) && RemoveDirectoryW(roots.pictures) && RemoveDirectoryW(folder));
}
}
int main() {
    assert(SUCCEEDED(RoInitialize(RO_INIT_SINGLETHREADED)));
    Calendar();
    Selection();
    Persistence();
    RoUninitialize();
    std::puts("Daily: clock/DST, wake, pause, monitor, local downloads only, no repeats, isolated preferences passed.");
}
