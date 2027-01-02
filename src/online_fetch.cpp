#include "online_fetch.h"
#include "source.h"
#include <winhttp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <roapi.h>
#include <strsafe.h>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>

namespace online {
namespace {
constexpr DWORD maxText = 3 * 1024 * 1024;
constexpr DWORD maxFile = 1024 * 1024 * 1024;

// Read short responses into the existing transfer buffer. Grow only when a
// subsequent byte arrives: Content-Length may be absent or describe gzip data.
struct ResponseBody {
    char block[65536];
    char* bytes=block;
    DWORD capacity=sizeof(block);
    ResponseBody()=default;
    ResponseBody(const ResponseBody&)=delete;
    ResponseBody& operator=(const ResponseBody&)=delete;
    ~ResponseBody() { if (bytes!=block) std::free(bytes); }

    bool Grow() {
        if (capacity>=maxText) return false;
        DWORD next=capacity*2;
        if (next>maxText) next=maxText;
        const bool local=bytes==block;
        auto p=static_cast<char*>(std::realloc(local ? nullptr : bytes,next));
        if (!p) return false;
        if (local) memcpy(p,block,sizeof(block));
        bytes=p;
        capacity=next;
        return true;
    }
};

// No WinHTTP import or background service in the offline playback path.
#define WINHTTP_CALLS(X) X(Open) X(Connect) X(OpenRequest) X(SetTimeouts) X(SetOption) \
    X(SendRequest) X(ReceiveResponse) X(QueryHeaders) X(QueryOption) X(ReadData) X(CloseHandle)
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

bool Transient(DWORD code) {
    return code==ERROR_WINHTTP_CANNOT_CONNECT || code==ERROR_WINHTTP_CONNECTION_ERROR ||
           code==ERROR_WINHTTP_RESEND_REQUEST;
}
const wchar_t* ConnectionFailure(DWORD code) {
    // WinHTTP maps several socket errors to 12029. Read the thread's last
    // socket error before closing any handles. Never log search terms or IPs.
    DWORD cause=0,n=sizeof(cause);
    if (Transient(code) && Network().QueryOption(nullptr,WINHTTP_OPTION_EXTENDED_ERROR,&cause,&n)) {
        switch (cause) {
        case WSAECONNREFUSED: return L"连接被拒绝";
        case WSAECONNRESET: return L"连接被重置";
        case WSAETIMEDOUT: return L"连接超时";
        case WSAEHOSTUNREACH: case WSAENETUNREACH: return L"网络不可达";
        }
    }
    if (code==ERROR_WINHTTP_TIMEOUT) return L"站点响应超时";
    if (code==ERROR_WINHTTP_NAME_NOT_RESOLVED) return L"无法解析站点地址";
    return L"暂时无法连接此站点";
}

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
        L"www.desktophut.com", L"media.desktophut.com",
        L"wallpapers.com", L"anibg.com", L"livewallpapers4free.com",
        L"wallpaperwaves.com", L"dl.wallpaperwaves.com", L"konachan.net", L"safebooru.org",
        L"images-api.nasa.gov", L"images-assets.nasa.gov", L"images.nasa.gov"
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
    // Wallpaper Waves identifies a work by a permanent numeric query id.
    // Ignore transient query parameters on direct media links as before.
    const bool postId=wcsstr(url,L"https://wallpaperwaves.com/ww2-download.php?post=")==url;
    for (; *url && (*url!=L'?' || postId); ++url) hash=(hash ^ *url)*16777619u;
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
    Handle session{};
    wchar_t current[4096];
    StringCchCopyW(current,4096,url);

    int retryHop=-1;
    for (int hop=0; hop<=4 && !cancelled;) {
        if (!session || retryHop==hop) {
            if (session) {
                Sleep(250);
                if (cancelled) return false;
                net.CloseHandle(session);
            }
            session.handle=net.Open(L"WispWall/0.2.0 (https://github.com/dongxuelian2/WispWall)",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0);
            if (!session || !net.SetTimeouts(session,7000,10000,10000,20000))
                return Fail(L"无法连接网络",GetLastError());
#ifdef WINHTTP_OPTION_DISABLE_GLOBAL_POOLING
            // WinHTTP can otherwise reuse a pooled connection across sessions.
            // Isolate only the retry so healthy searches still use keep-alive.
            if (retryHop>=0) {
                BOOL isolate=TRUE;
                net.SetOption(session,WINHTTP_OPTION_DISABLE_GLOBAL_POOLING,&isolate,sizeof(isolate));
            }
#endif
        }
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
        if (cancelled) return false;
        if (!net.SendRequest(req,nullptr,0,nullptr,0,0,0) || !net.ReceiveResponse(req,nullptr)) {
            DWORD code=GetLastError();
            // A transient connection failure can affect just one search host.
            // Use a fresh session once, before any response body has been read.
            // Keep the system proxy and the same redirect budget.
            if (!download && retryHop<0 && !cancelled && Transient(code)) {
                retryHop=hop;
                continue;
            }
            return Fail(ConnectionFailure(code),code);
        }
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
            ++hop;
            continue;
        }
        if (status!=200) return Fail(status==429 ? L"站点限流，请稍后再试或换一个来源" :
                                      L"站点暂时无法响应，请稍后再试",status);
        DWORD length=0;
        n=sizeof(length);
        if (net.QueryHeaders(req,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&length,&n,nullptr)
            && length>(download ? maxFile : maxText)) return Fail(L"资源超出大小限制。");
        InterlockedExchange(&total,static_cast<LONG>(length));

        ResponseBody body;
        DWORD used=0;
        ULONGLONG next=0;
        while (!cancelled) {
            char extra;
            char* buffer=body.block;
            DWORD room=sizeof(body.block);
            if (!download) {
                // At a full buffer, probe for EOF before allocating or
                // rejecting a response exactly at the decompressed limit.
                DWORD available=body.capacity-used;
                buffer=available ? body.bytes+used : &extra;
                if (available<room) room=available ? available : 1;
            }
            if (!net.ReadData(req,buffer,room,&n)) return Fail(L"网络连接中断",GetLastError());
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
            } else if (used==body.capacity) {
                if (!body.Grow()) return Fail(L"内存不足。");
                body.bytes[used]=extra;
            }
            used+=n;
        }
        if (cancelled) return false;
        // The Safebooru list API returns 200 with an empty body for zero hits.
        constexpr wchar_t dapi[]=L"/index.php?page=dapi&";
        if (!used && !length && !download && !_wcsicmp(host,L"safebooru.org") &&
            !wcsncmp(resource,dapi,ARRAYSIZE(dapi)-1)) {
            text=new(std::nothrow) wchar_t[1]{};
            return text || Fail(L"内存不足。");
        }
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
