#include "online_fetch.h"
#include "source.h"
#include <winhttp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <roapi.h>
#include <strsafe.h>
#include <cstring>
#include <initializer_list>
#include <new>

namespace online {
namespace {
constexpr DWORD maxText = 3 * 1024 * 1024;
constexpr DWORD maxFile = 1024 * 1024 * 1024;

// No WinHTTP import or background service in the offline playback path.
#define WINHTTP_CALLS(X) X(Open) X(Connect) X(OpenRequest) X(SetTimeouts) X(SetOption) \
    X(SendRequest) X(ReceiveResponse) X(QueryHeaders) X(ReadData) X(CloseHandle)
struct Http {
#define FIELD(name) decltype(&WinHttp##name) name = nullptr;
    WINHTTP_CALLS(FIELD)
#undef FIELD
    bool loaded = false;
    void Load() {
        auto dll = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return;
#define LOAD(name) if (!(name = reinterpret_cast<decltype(name)>(GetProcAddress(dll,"WinHttp" #name)))) return;
        WINHTTP_CALLS(LOAD)
#undef LOAD
        loaded = true;
    }
};
#undef WINHTTP_CALLS
// Use Windows one-time initialization instead of linking the C++ threading
// runtime for one guarded local constructor in the portable build.
BOOL CALLBACK LoadHttp(PINIT_ONCE,void* p,void**) {
    static_cast<Http*>(p)->Load();
    return TRUE;
}
Http& Network() {
    static INIT_ONCE once=INIT_ONCE_STATIC_INIT;
    static Http http{};
    InitOnceExecuteOnce(&once,LoadHttp,&http,nullptr);
    return http;
}
struct Handle {
    HINTERNET handle;
    ~Handle() { if (handle) Network().CloseHandle(handle); }
    operator HINTERNET() const { return handle; }
};

constexpr auto spacePrefix=L"https://media.wallpaperengine.space/wallpapers/";
bool SpaceVideo(const wchar_t* url) {
    if(wcsncmp(url,spacePrefix,wcslen(spacePrefix))) return false;
    auto leaf=url+wcslen(spacePrefix);
    if(*leaf==L'v' && leaf[1]>=L'0' && leaf[1]<=L'9') {
        auto p=leaf+1+wcsspn(leaf+1,L"0123456789");
        if(*p==L'/') leaf=p+1;
    }
    auto n=wcsspn(leaf,L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_");
    return n>0 && n<=220 && !wcscmp(leaf+n,L".mp4");
}
bool Split(const wchar_t* url, wchar_t (&host)[128], const wchar_t*& path) {
    if (!url || _wcsnicmp(url,L"https://",8) || wcslen(url)>=4096) return false;
    for (auto p=url; *p; ++p)
        if (*p<=32 || *p==127 || *p==L'\\' || *p==L'#') return false;
    auto start=url+8;
    path=wcschr(start,L'/');
    if (!path || path==start || path-start>=128) return false;
    StringCchCopyNW(host,128,start,path-start);
    if(SpaceVideo(url)) return true;
    static const wchar_t* const hosts[] = {
        L"motionbgs.com", L"wallhaven.cc", L"th.wallhaven.cc", L"w.wallhaven.cc",
        L"www.desktophut.com", L"media.desktophut.com"
    };
    for (auto h:hosts) if (!_wcsicmp(h,host)) return true;
    return false;
}

bool Folder(wchar_t (&dir)[MAX_PATH], bool portable) {
    if (portable) {
        DWORD n=GetModuleFileNameW(nullptr,dir,MAX_PATH);
        if (!n || n>=MAX_PATH || !PathRemoveFileSpecW(dir) || !PathAppendW(dir,L"wallpapers")) return false;
    } else if (FAILED(SHGetFolderPathW(nullptr,CSIDL_MYPICTURES,nullptr,SHGFP_TYPE_CURRENT,dir))
        || !PathAppendW(dir,L"WispWall")) return false;
    if (wcslen(dir)>MAX_PATH-120 || PathIsUNCW(dir)) return false;
    if (!CreateDirectoryW(dir,nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
    DWORD attr=GetFileAttributesW(dir);
    return attr!=INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}
struct Partial {
    wchar_t tmp[MAX_PATH]{}, dir[MAX_PATH]{};
    HANDLE file=INVALID_HANDLE_VALUE;
    ~Partial() { if (file!=INVALID_HANDLE_VALUE) CloseHandle(file); }

    bool Open() {
        GUID g{};
        wchar_t guid[40];
        if (FAILED(CoCreateGuid(&g)) || !StringFromGUID2(g,guid,40)) return false;
        for (bool portable : {true,false}) {
            if (!Folder(dir,portable)) continue;
            StringCchPrintfW(tmp,MAX_PATH,L"%ls\\%ls.part",dir,guid);
            file=CreateFileW(tmp,GENERIC_READ|GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
            if (file==INVALID_HANDLE_VALUE) continue;
            FILE_DISPOSITION_INFO remove{TRUE};
            if (SetFileInformationByHandle(file,FileDispositionInfo,&remove,sizeof(remove))) return true;
            CloseHandle(file);
            file=INVALID_HANDLE_VALUE;
            DeleteFileW(tmp);
        }
        return false;
    }

    const wchar_t* Type() {
        unsigned char bytes[16];
        DWORD n;
        if (SetFilePointer(file,0,nullptr,FILE_BEGIN)!=0 ||
            !ReadFile(file,bytes,16,&n,nullptr) || n!=16) return nullptr;
        if (!memcmp(bytes,"\xff\xd8\xff",3)) return L"jpg";
        if (!memcmp(bytes,"\x89PNG\r\n\x1a\n",8) && !memcmp(bytes+12,"IHDR",4)) return L"png";
        if (!memcmp(bytes+4,"ftyp",4) && bytes[0]==0 && bytes[1]==0 &&
            (bytes[2] || bytes[3]>=12)) return L"mp4";
        if (!memcmp(bytes,"RIFF",4) && !memcmp(bytes+8,"WEBPVP8",7)) return L"webp";
        return nullptr;
    }
    bool Save(const wchar_t* dest) {
        FILE_DISPOSITION_INFO keep{FALSE};
        if (!SetFileInformationByHandle(file,FileDispositionInfo,&keep,sizeof(keep))) return false;
        CloseHandle(file);
        file=INVALID_HANDLE_VALUE;
        if (MoveFileW(tmp,dest)) return true; // Never overwrite an existing local file.
        DeleteFileW(tmp);
        return false;
    }
};

void BaseName(wchar_t (&out)[108],const wchar_t* title,const wchar_t* url) {
    size_t n=0;
    for (auto p=title; *p && n<84; ++p) {
        if (*p<32 || wcschr(L"<>:\"/\\|?*",*p) || (*p>=0x202a && *p<=0x202e)
            || (*p>=0x2066 && *p<=0x2069)) continue;
        if (n || (*p!=L' ' && *p!=L'.')) out[n++]=*p;
    }
    while (n && (out[n-1]==L' ' || out[n-1]==L'.' || IS_HIGH_SURROGATE(out[n-1]))) --n;
    out[n]=0;
    if (!n) StringCchCopyW(out,108,L"Wallpaper");
    DWORD hash=2166136261u;
    for (; *url && *url!=L'?'; ++url) hash=(hash ^ *url)*16777619u;
    wchar_t tail[20];
    StringCchPrintfW(tail,20,L" · %08lx",hash);
    StringCchCatW(out,108,tail);
}

bool Media(const wchar_t* path) {
    DWORD attr=GetFileAttributesW(path);
    if (attr==INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    Source src;
    return !ResolveSource(path,src) && (src.kind==Kind::Video || src.kind==Kind::Image || src.kind==Kind::Animation);
}

// A browser download may have been renamed after import. Match only exact
// public video URLs in Windows' origin data on adjacent MP4s. Never consult
// unrelated folders, and never treat an origin record as a download command.
bool ExistingVideo(const wchar_t* dir,const wchar_t* url,wchar_t (&path)[MAX_PATH]) {
    char expected[384]{};
    int count=WideCharToMultiByte(CP_UTF8,0,url,-1,expected,sizeof(expected),nullptr,nullptr);
    if(count<=1) return false;
    wchar_t pattern[MAX_PATH];
    StringCchPrintfW(pattern,MAX_PATH,L"%ls\\*.mp4",dir);
    WIN32_FIND_DATAW data{};
    auto files=FindFirstFileExW(pattern,FindExInfoBasic,&data,FindExSearchNameMatch,nullptr,0);
    if(files==INVALID_HANDLE_VALUE) return false;
    bool found=false;
    do {
        if(data.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) continue;
        wchar_t zone[MAX_PATH];
        if(FAILED(StringCchPrintfW(path,MAX_PATH,L"%ls\\%ls",dir,data.cFileName)) ||
           FAILED(StringCchPrintfW(zone,MAX_PATH,L"%ls:Zone.Identifier",path))) continue;
        HANDLE in=CreateFileW(zone,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(in==INVALID_HANDLE_VALUE) continue;
        DWORD n=0;
        char bytes[4097]{};
        BOOL ok=ReadFile(in,bytes,sizeof(bytes)-1,&n,nullptr);
        CloseHandle(in);
        if(!ok || !n) continue;
        auto p=strstr(bytes,"\nHostUrl=");
        if(!p) continue;
        p+=9;
        size_t len=strcspn(p,"\r\n");
        if(len==size_t(count-1) && !memcmp(p,expected,len) && Media(path)) {found=true;break;}
    } while(FindNextFileW(files,&data));
    FindClose(files);
    return found;
}
}

bool Directory(wchar_t (&path)[MAX_PATH]) {
    // Use the same writability check as a transfer, including the fallback
    // when a portable installation is in a read-only directory.
    Partial test;
    return test.Open() && SUCCEEDED(StringCchCopyW(path,MAX_PATH,test.dir));
}
bool Allowed(const wchar_t* url) {
    wchar_t host[128];
    const wchar_t* path;
    return Split(url,host,path);
}

bool Job::Fail(const wchar_t* why,DWORD code) {
    if (code) StringCchPrintfW(error,ARRAYSIZE(error),L"%ls (%lu)",why,code);
    else StringCchCopyW(error,ARRAYSIZE(error),why);
    return false;
}
void Job::Release() {
    if (!InterlockedDecrement(&refs)) { delete[] text; delete this; }
}
static LONG running, serial;
bool Job::Start() {
    if (!Allowed(url)) return Fail(L"链接不属于支持的壁纸站点。");
    if (InterlockedIncrement(&running)>10) {
        InterlockedDecrement(&running);
        return Fail(L"请求过于频繁，请稍后重试。");
    }
    token=InterlockedIncrement(&serial);
    InterlockedIncrement(&refs);
    HANDLE thread=CreateThread(nullptr,0,Worker,this,0,nullptr);
    if (!thread) {
        InterlockedDecrement(&running);
        Release();
        return Fail(L"无法启动下载线程。");
    }
    CloseHandle(thread);
    return true;
}
DWORD WINAPI Job::Worker(void* arg) {
    auto j=static_cast<Job*>(arg);
    HRESULT initialized=RoInitialize(RO_INIT_MULTITHREADED);
    bool ok=j->Fetch();
    if (SUCCEEDED(initialized)) RoUninitialize();
    InterlockedExchange(&j->done,ok ? 1 : -1);
    if (!j->cancelled) PostMessageW(j->window,finished,j->token,0);
    InterlockedDecrement(&running);
    j->Release();
    return 0;
}

bool Job::Fetch() {
    Partial partial;
    wchar_t name[108]{};
    if (download) {
        if (!partial.Open()) return Fail(L"无法写入壁纸目录，请检查权限。");
        BaseName(name,title,url);
        for (auto ext : {L"jpg",L"png",L"webp",L"mp4"}) {
            StringCchPrintfW(path,MAX_PATH,L"%ls\\%ls.%ls",partial.dir,name,ext);
            if (Media(path)) return true;
        }
        if (SpaceVideo(url) && ExistingVideo(partial.dir,url,path)) return true;
    }
    auto& net=Network();
    if (!net.loaded) return Fail(L"系统网络组件不可用。");
    Handle session{net.Open(L"WispWall/1.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if (!session || !net.SetTimeouts(session,7000,10000,10000,20000))
        return Fail(L"无法连接网络",GetLastError());
    wchar_t current[4096];
    StringCchCopyW(current,4096,url);

    for (int hop=0; hop<=4 && !cancelled; ++hop) {
        wchar_t host[128];
        const wchar_t* resource;
        if (!Split(current,host,resource) || (SpaceVideo(url) && !SpaceVideo(current)))
            return Fail(L"站点重定向到了不支持的地址。");
        Handle server{net.Connect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0)};
        Handle req{server ? net.OpenRequest(server,L"GET",resource,nullptr,nullptr,nullptr,
                       WINHTTP_FLAG_SECURE|WINHTTP_FLAG_ESCAPE_DISABLE) : nullptr};
        DWORD flags=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        if (!req || !net.SetOption(req,WINHTTP_OPTION_DISABLE_FEATURE,&flags,sizeof(flags)))
            return Fail(L"无法建立请求",GetLastError());
        if (!download) {
            DWORD decode=WINHTTP_DECOMPRESSION_FLAG_GZIP|WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
            net.SetOption(req,WINHTTP_OPTION_DECOMPRESSION,&decode,sizeof(decode));
        }
        if (!net.SendRequest(req,nullptr,0,nullptr,0,0,0) || !net.ReceiveResponse(req,nullptr))
            return Fail(L"网络连接失败，请检查代理或稍后再试",GetLastError());
        DWORD status=0,n=sizeof(status);
        if (!net.QueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&n,nullptr))
            return Fail(L"站点响应无效。");
        if (status==301 || status==302 || status==303 || status==307 || status==308) {
            wchar_t location[4096];
            n=sizeof(location);
            if (!net.QueryHeaders(req,WINHTTP_QUERY_LOCATION,nullptr,location,&n,nullptr))
                return Fail(L"站点未提供下载地址。");
            if (*location==L'/' && location[1]!=L'/') {
                if (FAILED(StringCchPrintfW(current,4096,L"https://%ls%ls",host,location)))
                    return Fail(L"下载地址过长。");
            } else StringCchCopyW(current,4096,location);
            continue;
        }
        if (status!=200) return Fail(status==429 ? L"站点限流，请稍后再试或换一个来源" :
                                      L"站点暂时无法响应，请稍后再试",status);
        DWORD length=0;
        n=sizeof(length);
        if (net.QueryHeaders(req,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&length,&n,nullptr)
            && length>(download ? maxFile : maxText)) return Fail(L"资源超出大小限制。");
        InterlockedExchange(&total,static_cast<LONG>(length));

        struct Buffer {
            char* bytes;
            ~Buffer() { delete[] bytes; }
        } body{download ? nullptr : new(std::nothrow) char[maxText]};
        if (!download && !body.bytes) return Fail(L"内存不足。");
        char buffer[65536];
        DWORD used=0;
        ULONGLONG next=0;
        while (!cancelled) {
            if (!net.ReadData(req,buffer,sizeof(buffer),&n)) return Fail(L"网络连接中断",GetLastError());
            if (!n) break;
            if (used+n>(download ? maxFile : maxText)) return Fail(L"资源超出大小限制。");
            if (download) {
                DWORD written;
                if (!WriteFile(partial.file,buffer,n,&written,nullptr) || written!=n)
                    return Fail(L"写入失败，请检查剩余磁盘空间。");
                InterlockedExchange(&received,static_cast<LONG>(used+n));
                if (GetTickCount64()>=next) {
                    PostMessageW(window,progress,token,0);
                    next=GetTickCount64()+150;
                }
            } else memcpy(body.bytes+used,buffer,n);
            used+=n;
        }
        if (cancelled) return false;
        if (!used || (download && length && used!=length)) return Fail(L"站点返回的资源不完整。");
        if (!download) {
            int count=MultiByteToWideChar(CP_UTF8,0,body.bytes,used,nullptr,0);
            if (!count || memchr(body.bytes,0,used)) return Fail(L"站点返回的内容无效。");
            text=new(std::nothrow) wchar_t[count+1];
            if (!text) return Fail(L"内存不足。");
            MultiByteToWideChar(CP_UTF8,0,body.bytes,used,text,count);
            text[count]=0;
            return true;
        }
        auto ext=partial.Type();
        if (!ext || (SpaceVideo(url) && wcscmp(ext,L"mp4"))) return Fail(L"该地址没有返回支持的图片或 MP4。");
        StringCchPrintfW(path,MAX_PATH,L"%ls\\%ls.%ls",partial.dir,name,ext);
        if (cancelled) return false;
        if (!partial.Save(path)) return Fail(L"保存失败，请检查权限或同名文件。");
        if (!Media(path)) { DeleteFileW(path); return Fail(L"无法识别壁纸格式。"); }
        return true;
    }
    return Fail(L"站点重定向过多。");
}
}
