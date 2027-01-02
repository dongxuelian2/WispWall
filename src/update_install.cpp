#include "update.h"
#include "update_install.h"
#include <strsafe.h>
#include <cwchar>

namespace update {
namespace {
struct File {
    HANDLE h;
    explicit File(HANDLE value=nullptr):h(value==INVALID_HANDLE_VALUE?nullptr:value){}
    File(const File&)=delete;
    ~File() { if (h) CloseHandle(h); }
    HANDLE release() { auto result=h; h=nullptr; return result; }
    bool inherit(HANDLE source,DWORD rights=0) {
        return DuplicateHandle(GetCurrentProcess(),source,GetCurrentProcess(),&h,
                               rights,TRUE,rights ? 0 : DUPLICATE_SAME_ACCESS);
    }
};

// Pass only the listed handles. The extractor must not inherit open wallpaper
// files, the single-instance mutex or WebView handles.
HANDLE Launch(const wchar_t* image,wchar_t* line,HANDLE* handles,DWORD count,bool redirect) {
    STARTUPINFOEXW info{};
    info.StartupInfo.cb=sizeof(info);
    if (redirect) {
        info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        info.StartupInfo.hStdInput=handles[0];
        info.StartupInfo.hStdOutput=handles[1];
        info.StartupInfo.hStdError=handles[2];
    }
    SIZE_T bytes=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    auto list=static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(),0,bytes));
    if (!list) return nullptr;
    PROCESS_INFORMATION pi{};
    if (InitializeProcThreadAttributeList(list,1,0,&bytes)) {
        info.lpAttributeList=list;
        if (UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,
                                      sizeof(HANDLE)*count,nullptr,nullptr)) {
            if (CreateProcessW(image,line,nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT|
                               CREATE_NO_WINDOW,nullptr,nullptr,&info.StartupInfo,&pi))
                CloseHandle(pi.hThread);
        }
        DeleteProcThreadAttributeList(list);
    }
    HeapFree(GetProcessHeap(),0,list);
    return pi.hProcess;
}
bool Rewind(HANDLE file) { return SetFilePointerEx(file,{},nullptr,FILE_BEGIN)!=FALSE; }
bool ValidSize(HANDLE file) {
    LARGE_INTEGER n{};
    return GetFileSizeEx(file,&n) && n.QuadPart>0 && n.QuadPart<=16*1024*1024;
}
} // namespace

HANDLE Temporary() {
    wchar_t dir[MAX_PATH],path[MAX_PATH],suffix[40];
    GUID id{};
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if (!n || n>=MAX_PATH || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,suffix,40) ||
        FAILED(StringCchPrintfW(path,MAX_PATH,L"%lsWispWall-%ls.tmp",dir,suffix))) return nullptr;
    File f(CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
                       FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr));
    return f.release();
}

HANDLE UnpackVerified(HANDLE archive) {
    // Stream just the main binary. No ZIP path is used as a filesystem path.
    wchar_t tar[MAX_PATH],line[]=L"tar.exe -xOf - WispWall/WispWall.exe";
    UINT n=GetSystemDirectoryW(tar,MAX_PATH);
    if (!n || n>=MAX_PATH || FAILED(StringCchCatW(tar,MAX_PATH,L"\\tar.exe"))) return nullptr;
    File out(Temporary()),sink(CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                          nullptr,OPEN_EXISTING,0,nullptr));
    File input,output,errors;
    if (!out.h || !sink.h || !Rewind(archive) || !input.inherit(archive) ||
        !output.inherit(out.h) || !errors.inherit(sink.h)) return nullptr;
    HANDLE handles[]={input.h,output.h,errors.h};
    File proc(Launch(tar,line,handles,ARRAYSIZE(handles),true));
    DWORD code=1;
    if (!proc.h || WaitForSingleObject(proc.h,30000)!=WAIT_OBJECT_0 ||
        !GetExitCodeProcess(proc.h,&code) || code || !ValidSize(out.h)) return nullptr;
    return out.release();
}

namespace {
struct Handoff {
    DWORD bytes;
    HANDLE parent,ready,mutex;
    wchar_t version[40];
    BOOL committed;
    Desktop desktop;
};
struct View {
    Handoff* data;
    View(HANDLE section,DWORD access):data(static_cast<Handoff*>(
        MapViewOfFile(section,access,0,0,sizeof(Handoff)))) {}
    ~View() { if (data) UnmapViewOfFile(data); }
};
struct Paths {
    wchar_t exe[MAX_PATH],backup[MAX_PATH],stage[MAX_PATH];
    bool Set(DWORD pid) {
        DWORD n=GetModuleFileNameW(nullptr,exe,MAX_PATH);
        return n && n<MAX_PATH && pid &&
            SUCCEEDED(StringCchPrintfW(backup,MAX_PATH,L"%ls.%lu.old",exe,pid)) &&
            SUCCEEDED(StringCchPrintfW(stage,MAX_PATH,L"%ls.%lu.new",exe,pid));
    }
};
bool Transfer(HANDLE source,HANDLE dest,bool compare) {
    if (!Rewind(source)) return false;
    BYTE block[16384],other[16384];
    DWORD read,used;
    do {
        if (!ReadFile(source,block,sizeof(block),&read,nullptr)) return false;
        if (compare) {
            if (!ReadFile(dest,other,sizeof(other),&used,nullptr) || used!=read ||
                memcmp(block,other,used)) return false;
        } else if (!WriteFile(dest,block,read,&used,nullptr) || used!=read) return false;
    } while (read==sizeof(block));
    return true;
}

bool StartReplacement(const Paths& p,HANDLE source,HANDLE single,const wchar_t* version,
                      const Desktop& desktop) {
    // Hold a read lock through process creation. Match the final image to
    // the verified, exclusively open output of the extractor.
    File lock(CreateFileW(p.exe,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if (!lock.h || !Transfer(source,lock.h,true)) return false;
    File mapping(CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Handoff),nullptr));
    File ready(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    File section,signal,mutex,parent;
    if (!mapping.h || !ready.h || !section.inherit(mapping.h,FILE_MAP_READ) ||
        !signal.inherit(ready.h,EVENT_MODIFY_STATE) || !mutex.inherit(single,SYNCHRONIZE) ||
        !parent.inherit(GetCurrentProcess(),SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION)) return false;
    View view(mapping.h,FILE_MAP_WRITE);
    Handoff* packet=view.data;
    if (!packet) return false;
    packet->bytes=sizeof(Handoff);
    packet->parent=parent.h;
    packet->ready=signal.h;
    packet->mutex=mutex.h;
    packet->desktop=desktop;
    wchar_t line[MAX_PATH+64];
    if (FAILED(StringCchCopyW(packet->version,ARRAYSIZE(packet->version),version)) ||
        FAILED(StringCchPrintfW(line,ARRAYSIZE(line),L"\"%ls\" --updated %lu",p.exe,
                                HandleToULong(section.h)))) return false;
    HANDLE handles[]={section.h,signal.h,mutex.h,parent.h};
    File proc(Launch(p.exe,line,handles,ARRAYSIZE(handles),false));
    if (!proc.h) return false;
    HANDLE wait[]={proc.h,ready.h};
    if (WaitForMultipleObjects(ARRAYSIZE(wait),wait,FALSE,5000)!=WAIT_OBJECT_0+1) return false;
    packet->committed=TRUE;
    return true;
}
} // namespace

bool Relaunch(HANDLE executable,const wchar_t* version,HANDLE single,const Desktop& desktop) {
    Paths p;
    if (!p.Set(GetCurrentProcessId()) || !ValidSize(executable)) return false;
    bool saved;
    {
        File out(CreateFileW(p.stage,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        if (!out.h) return false;
        saved=Transfer(executable,out.h,false) && FlushFileBuffers(out.h);
    }
    // Rename within one directory. Never overwrite a pre-existing backup.
    if (saved && MoveFileW(p.exe,p.backup)) {
        if (MoveFileW(p.stage,p.exe)) {
            if (StartReplacement(p,executable,single,version,desktop)) return true;
            MoveFileW(p.exe,p.stage);
        }
        if (!MoveFileW(p.backup,p.exe))
            MessageBoxW(nullptr,p.backup,L"WispWall 更新失败，请从以下位置恢复原程序",MB_ICONERROR);
    }
    DeleteFileW(p.stage);
    return false;
}

bool TakeOver(const wchar_t* argument,HANDLE& single,Desktop& desktop) {
    wchar_t* end;
    DWORD value=wcstoul(argument,&end,10);
    if (!value || *end || value==MAXDWORD) return false;
    File section(ULongToHandle(value));
    View view(section.h,FILE_MAP_READ);
    auto packet=view.data;
    if (!packet || packet->bytes!=sizeof(Handoff) || packet->version[39] ||
        wcscmp(packet->version,WISP_VERSION) || packet->desktop.count>daily::monitors) return false;
    File parent(packet->parent),ready(packet->ready);
    Paths p;
    if (!p.Set(GetProcessId(parent.h)) || WaitForSingleObject(parent.h,0)!=WAIT_TIMEOUT ||
        !SetEvent(ready.h) || WaitForSingleObject(parent.h,30000)!=WAIT_OBJECT_0 ||
        !packet->committed) return false;
    desktop=packet->desktop;
    single=packet->mutex;
    SetHandleInformation(single,HANDLE_FLAG_INHERIT,0);
    DeleteFileW(p.backup);
    return true;
}
} // namespace update
