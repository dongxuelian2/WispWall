#include "collection_fetch.h"
#include "http.h"
#include "source.h"
#include <bcrypt.h>
#include <roapi.h>
#include <shlobj.h>
#include <strsafe.h>
#ifdef __MINGW32__
// MinGW defines both boolean and BYTE as the same IReference specialization.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <new>
#include <utility>

namespace collection {
namespace {
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Ref = Microsoft::WRL::Wrappers::HStringReference;
constexpr DWORD MiB = 1024 * 1024, MaxJson = MiB / 2, MaxCover = 2 * MiB;
constexpr wchar_t Root[] = L"/dongxuelian2/WispWall-Collection/main";
constexpr auto Invalid = L"合集清单的格式或壁纸信息无效。";
constexpr auto Interrupted = L"已取消下载。";
constexpr auto Mismatch = L"壁纸大小或 SHA-256 校验失败，请刷新合集后重试。";
constexpr auto BadCover = L"封面格式或 SHA-256 校验失败。";
constexpr auto Conflict = L"壁纸目录中已有同名文件，内容不同，未覆盖。";
constexpr auto CannotSave = L"无法保存到本机壁纸目录，请检查写入权限和磁盘空间。";

bool Cancelled(volatile LONG* flag) {
    return flag && InterlockedCompareExchange(flag, 0, 0);
}

template<size_t N> bool Text(const wchar_t (&s)[N]) {
    const auto end = std::wmemchr(s, 0, N);
    if (!end || end == s || *s == L' ' || end[-1] == L' ') return false;
    for (auto p = s; p < end; ++p) {
        if (*p < 32 || (*p >= 127 && *p <= 159) || (*p >= 0x2028 && *p <= 0x202e) ||
            (*p >= 0x2066 && *p <= 0x2069) || IS_LOW_SURROGATE(*p)) return false;
        if (IS_HIGH_SURROGATE(*p)) {
            ++p;
            if (!IS_LOW_SURROGATE(*p)) return false;
        }
    }
    return true;
}

bool Reserved(const wchar_t* s) {
    size_t n = wcscspn(s, L".");
    while (n && s[n-1] == L' ') --n;
    if (n == 3)
        return !_wcsnicmp(s,L"con",3) || !_wcsnicmp(s,L"prn",3) ||
               !_wcsnicmp(s,L"aux",3) || !_wcsnicmp(s,L"nul",3);
    if (n == 4 && (!_wcsnicmp(s,L"com",3) || !_wcsnicmp(s,L"lpt",3)))
        return wcschr(L"0123456789¹²³",s[3]) != nullptr;
    return n == 6 ? !_wcsnicmp(s,L"conin$",6) : n == 7 && !_wcsnicmp(s,L"conout$",7);
}

DWORD Limit(const wchar_t* ext) {
    if (!wcscmp(ext,L"wwp")) return 8 * MiB;
    if (!wcscmp(ext,L"hlsl")) return MiB / 4;
    if (!wcscmp(ext,L"gif") || !wcscmp(ext,L"webp")) return 128 * MiB;
    for (auto name : {L"jpg",L"jpeg",L"png",L"bmp",L"mp4",L"m4v",L"mov",L"mkv",L"webm",L"avi",L"wmv"})
        if (!wcscmp(name,ext)) return 1024 * MiB;
    return 0;
}

bool Valid(const Item& item) {
    if (!Text(item.id) || !Text(item.title) || !Text(item.description) || !Text(item.extension) ||
        !Text(item.sha256) || !Text(item.coverSha256)) return false;
    for (auto hash : {item.sha256,item.coverSha256})
        if (wcsspn(hash,L"0123456789abcdefABCDEF") != 64) return false;
    const size_t n = wcsspn(item.id,L"abcdefghijklmnopqrstuvwxyz0123456789-_");
    return n && !item.id[n] && !wcschr(L"-_",item.id[0]) && !wcschr(L"-_",item.id[n-1]) &&
           !Reserved(item.id) && !Reserved(item.title) && !wcspbrk(item.title,L":/\\*?\"<>|") &&
           *item.title != L'.' && item.title[wcslen(item.title)-1] != L'.' &&
           item.version && item.version <= INT_MAX && item.size && item.size <= Limit(item.extension);
}

template<size_t N> bool Field(IJsonObject* obj,const wchar_t* key,wchar_t (&out)[N]) {
    HString value;
    if (FAILED(obj->GetNamedString(Ref(key).Get(),value.GetAddressOf()))) return false;
    UINT32 n;
    auto p = value.GetRawBuffer(&n);
    return n && n < N && n == wcslen(p) && SUCCEEDED(StringCchCopyW(out,N,p));
}

bool Number(IJsonObject* obj,const wchar_t* key,DWORD& out) {
    double v;
    if (FAILED(obj->GetNamedNumber(Ref(key).Get(),&v)) ||
        !(v >= 1 && v <= INT_MAX && v == DWORD(v))) return false;
    out = DWORD(v);
    return true;
}

bool Parse(const BYTE* data,DWORD size,Catalog& out) {
    out.count = 0;
    if (!data || !size || size > MaxJson || memchr(data,0,size)) return false;
    std::unique_ptr<wchar_t[]> json(new(std::nothrow) wchar_t[size+1]);
    int skip = size >= 3 && !memcmp(data,"\xef\xbb\xbf",3) ? 3 : 0;
    int n = json ? MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,
        reinterpret_cast<const char*>(data+skip),size-skip,json.get(),size) : 0;
    if (!n) return false;
    json[n] = 0;
    ComPtr<IJsonValueStatics> parser;
    ComPtr<IJsonValue> root;
    ComPtr<IJsonObject> doc;
    ComPtr<IJsonArray> items;
    ComPtr<ABI::Windows::Foundation::Collections::IVector<IJsonValue*>> vector;
    DWORD version;
    UINT32 count;
    if (FAILED(RoGetActivationFactory(Ref(RuntimeClass_Windows_Data_Json_JsonValue).Get(),
                                       IID_PPV_ARGS(&parser))) ||
        FAILED(parser->Parse(Ref(json.get(),n).Get(),&root)) || FAILED(root->GetObject(&doc)) ||
        !Number(doc.Get(),L"version",version) || version != 1 ||
        FAILED(doc->GetNamedArray(Ref(L"items").Get(),&items)) || FAILED(items.As(&vector)) ||
        FAILED(vector->get_Size(&count)) || count > MaxItems) return false;
    for (UINT32 i=0;i<count;++i) {
        ComPtr<IJsonObject> obj;
        auto& item = out.items[i];
        if (FAILED(items->GetObjectAt(i,&obj)) || !Field(obj.Get(),L"id",item.id) ||
            !Field(obj.Get(),L"title",item.title) || !Field(obj.Get(),L"description",item.description) ||
            !Field(obj.Get(),L"extension",item.extension) || !Field(obj.Get(),L"sha256",item.sha256) ||
            !Field(obj.Get(),L"coverSha256",item.coverSha256) || !Number(obj.Get(),L"size",item.size) ||
            !Number(obj.Get(),L"version",item.version) || !Valid(item)) return false;
        for (UINT32 j=0;j<i;++j)
            if (!wcscmp(item.id,out.items[j].id)) return false;
    }
    out.count = int(count);
    return true;
}

void Resource(const Item& item,bool cover,wchar_t (&path)[256]) {
    // The only variable components are a checked ASCII slug, number and suffix.
    StringCchPrintfW(path,ARRAYSIZE(path),L"%ls/wallpapers/%ls/%lu/%ls.%ls",Root,item.id,
                     item.version,cover ? L"cover" : item.id,cover ? L"jpg" : item.extension);
}

struct Hash {
    BCRYPT_HASH_HANDLE handle = nullptr;
    Hash() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&handle,nullptr,0,nullptr,0,0); }
    ~Hash() { if (handle) BCryptDestroyHash(handle); }
    bool Add(BYTE* data,DWORD n) { return handle && BCryptHashData(handle,data,n,0) >= 0; }
    bool Match(const wchar_t* expected) {
        BYTE bytes[32];
        if (!handle || BCryptFinishHash(handle,bytes,sizeof(bytes),0) < 0) return false;
        constexpr auto digits = L"0123456789abcdef";
        wchar_t hex[65]{};
        int i=0;
        for (BYTE b : bytes) {
            hex[i++] = digits[b >> 4];
            hex[i++] = digits[b & 15];
        }
        return !_wcsicmp(hex,expected);
    }
};

bool Verified(const Item& item,const Cover& c) {
    Hash hash;
    return c.bytes && c.size >= 4 && c.size <= MaxCover && !memcmp(c.bytes.get(),"\xff\xd8\xff",3) &&
           hash.Add(c.bytes.get(),c.size) && hash.Match(item.coverSha256);
}

// A response is either a bounded in-memory catalog/cover or a streamed asset.
// The latter is hashed while writing to a unique file in the final directory.
struct Transfer {
    DWORD limit;
    Cover* body;
    HANDLE file = nullptr;
    Hash* hash = nullptr;
    volatile LONG* received = nullptr;
    DWORD used = 0;
    DWORD capacity = 0;

    bool Reserve(DWORD size) {
        if (size <= capacity) return true;
        auto bigger = new(std::nothrow) BYTE[size];
        if (!bigger) return false;
        if (used) memcpy(bigger,body->bytes.get(),used);
        body->bytes.reset(bigger);
        capacity = size;
        return true;
    }
    bool Append(BYTE* data,DWORD n) {
        if (body) {
            if (used+n > capacity) {
                DWORD next = capacity ? capacity*2 : 16384;
                if (next < used+n) next=used+n;
                if (!Reserve(next > limit ? limit : next)) return false;
            }
            memcpy(body->bytes.get()+used,data,n);
            body->size = used+n;
        } else {
            DWORD written;
            if (!hash->Add(data,n) || !WriteFile(file,data,n,&written,nullptr) || written != n) return false;
        }
        used += n;
        if (received) InterlockedExchange(received,LONG(used));
        return true;
    }
};

const wchar_t* Fetch(const wchar_t* path,Transfer& sink,volatile LONG* cancel) {
    if (Cancelled(cancel)) return Interrupted;
    auto& net = http::Network();
    if (!net.loaded) return L"系统网络组件不可用。";
    http::Handle session{net.Open(http::agent,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if (!session || !net.SetTimeouts(session,5000,8000,8000,15000)) return L"无法打开网络连接。";
    http::Handle conn{net.Connect(session,L"raw.githubusercontent.com",INTERNET_DEFAULT_HTTPS_PORT,0)};
    http::Handle req{conn ? net.OpenRequest(conn,L"GET",path,nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE) : nullptr};
    DWORD flags = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD status,n=sizeof(status);
    if (!req || !net.SetOption(req,WINHTTP_OPTION_DISABLE_FEATURE,&flags,sizeof(flags)) ||
        !net.SendRequest(req,nullptr,0,nullptr,0,0,0) || !net.ReceiveResponse(req,nullptr) ||
        !net.QueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&n,nullptr))
        return L"无法连接 GitHub 合集，请检查网络后重试。";
    if (status == 404) return L"GitHub 合集资源不存在，请刷新后重试。";
    if (status != 200) return L"GitHub 未返回合集资源，请稍后重试。";
    DWORD length = 0;
    n = sizeof(length);
    if (net.QueryHeaders(req,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&length,&n,nullptr)) {
        if (!length || length > sink.limit || (!sink.body && length != sink.limit)) return Mismatch;
        if (sink.body && !sink.Reserve(length)) return L"读取合集时内存不足。";
        sink.limit=length;
    } else length=0;
    BYTE block[65536];
    for (;;) {
        if (Cancelled(cancel)) return Interrupted;
        if (!net.ReadData(req,block,sizeof(block),&n)) return L"合集下载中断，请重试。";
        if (!n) break;
        if (n > sink.limit-sink.used) return Mismatch;
        if (!sink.Append(block,n)) return sink.body ? L"读取合集时内存不足。" : CannotSave;
    }
    if (!sink.used || (length && sink.used != length) || (!sink.body && sink.used != sink.limit)) return Mismatch;
    return Cancelled(cancel) ? Interrupted : nullptr;
}

bool Directory(wchar_t* path,bool create) {
    if (!path[0] || path[1] != L':' || path[2] != L'\\' || wcspbrk(path+2,L":/*?\"<>|")) return false;
    const wchar_t root[] = {path[0],L':',L'\\',0};
    UINT drive = GetDriveTypeW(root);
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK) return false;
    // Never traverse a parent junction, including one above the application
    // or the redirected Pictures folder. Only create the last component.
    for (wchar_t* start=path+3;;) {
        auto end = wcschr(start,L'\\');
        if (end) *end=0;
        auto len = wcslen(start);
        bool valid = len && start[len-1] != L'.' && start[len-1] != L' ';
        DWORD attr = valid ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
        if (valid && !end && create && attr == INVALID_FILE_ATTRIBUTES &&
            (CreateDirectoryW(path,nullptr) || GetLastError() == ERROR_ALREADY_EXISTS))
            attr = GetFileAttributesW(path);
        if (end) *end=L'\\';
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DEVICE))) return false;
        if (!end) return true;
        start=end+1;
    }
}

struct Location {
    wchar_t dir[1024]{}, file[1024]{}, poster[1024]{};
    bool Open(const Item& item,bool portable,bool create) {
        if (portable) {
            DWORD n=GetModuleFileNameW(nullptr,dir,ARRAYSIZE(dir));
            if (!n || n>=ARRAYSIZE(dir)) return false;
            auto slash=wcsrchr(dir,L'\\');
            if (!slash) return false;
            *slash=0;
        } else if (FAILED(SHGetFolderPathW(nullptr,CSIDL_MYPICTURES|CSIDL_FLAG_DONT_VERIFY,
                                            nullptr,SHGFP_TYPE_CURRENT,dir))) return false;
        if (FAILED(StringCchCatW(dir,ARRAYSIZE(dir),portable ? L"\\wallpapers" : L"\\WispWall")) ||
            !Directory(dir,create) || FAILED(StringCchCatW(dir,ARRAYSIZE(dir),L"\\Collection")) ||
            !Directory(dir,create)) return false;
        wchar_t tag[9]{};
        StringCchCopyNW(tag,ARRAYSIZE(tag),item.sha256,8);
        for (auto& c:tag) if (c>=L'A' && c<=L'F') c+=L'a'-L'A';
        return SUCCEEDED(StringCchPrintfW(file,ARRAYSIZE(file),L"%ls\\%ls · %ls.%ls",
                                          dir,item.title,tag,item.extension)) &&
               SUCCEEDED(StringCchPrintfW(poster,ARRAYSIZE(poster),L"%ls.jpg",file));
    }
};

bool Recognized(const wchar_t* file) {
    Source source;
    return !ResolveSource(file,source) && (source.kind == Kind::Image || source.kind == Kind::Animation ||
           source.kind == Kind::Video || source.kind == Kind::Scene);
}

struct Reader {
    HANDLE handle;
    explicit Reader(const wchar_t* path)
        : handle(CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)) {}
    ~Reader() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    DWORD Size() const {
        BY_HANDLE_FILE_INFORMATION info;
        if (handle == INVALID_HANDLE_VALUE || GetFileType(handle) != FILE_TYPE_DISK ||
            !GetFileInformationByHandle(handle,&info) || info.nFileSizeHigh ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_DEVICE)))
            return 0;
        return info.nFileSizeLow;
    }
};

bool Existing(const Item& item,const wchar_t* path,bool cover,volatile LONG* cancel) {
    Reader in(path);
    DWORD size=in.Size();
    if (!size || (cover ? size > MaxCover : size != item.size)) return false;
    Hash hash;
    BYTE bytes[65536];
    DWORD n;
    do {
        if (Cancelled(cancel) || !ReadFile(in.handle,bytes,sizeof(bytes),&n,nullptr) ||
            (n && !hash.Add(bytes,n))) return false;
    } while (n);
    return hash.Match(cover ? item.coverSha256 : item.sha256) && Recognized(path);
}

// The temporary name ends in the real extension so ResolveSource can check
// the fully written asset before it becomes visible at its permanent path.
struct Stage {
    wchar_t path[1024]{};
    HANDLE handle=INVALID_HANDLE_VALUE;
    bool DeleteOnClose(bool enabled) {
        FILE_DISPOSITION_INFO disposition{enabled};
        return SetFileInformationByHandle(handle,FileDispositionInfo,&disposition,sizeof(disposition));
    }
    ~Stage() {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        else if (*path) DeleteFileW(path);
    }
    bool Start(const wchar_t* dir,const wchar_t* ext) {
        GUID id;
        wchar_t name[40];
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,name,ARRAYSIZE(name))) return false;
        wchar_t candidate[1024];
        if (FAILED(StringCchPrintfW(candidate,ARRAYSIZE(candidate),L"%ls\\%ls.part.%ls",dir,name,ext))) return false;
        handle=CreateFileW(candidate,GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                           FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if (handle == INVALID_HANDLE_VALUE) return false;
        // Closing the library can end the process during a blocking WinHTTP
        // call. Kernel cleanup must suffice even if no destructors run.
        if (!DeleteOnClose(true)) {
            CloseHandle(handle);
            handle=INVALID_HANDLE_VALUE;
            DeleteFileW(candidate);
            return false;
        }
        StringCchCopyW(path,ARRAYSIZE(path),candidate);
        return true;
    }
    bool Seal() {
        // ResolveSource opens a separate, read-only handle. Disarm deletion
        // only after all bytes have arrived and their digest has matched.
        if (!DeleteOnClose(false)) return false;
        CloseHandle(handle);
        handle=INVALID_HANDLE_VALUE;
        return true;
    }
    bool Finish(const wchar_t* dest) {
        if (!MoveFileW(path,dest)) return false; // Never replace another file.
        *path=0;
        return true;
    }
};

const wchar_t* Save(const Item& item,Location& place,Stage& asset,bool haveFile,
                    const Cover* cover,volatile LONG* cancel,volatile LONG* received) {
    const bool havePoster = GetFileAttributesW(place.poster) != INVALID_FILE_ATTRIBUTES;
    Cover fetched;
    Stage poster;
    if (havePoster) {
        if (!Existing(item,place.poster,true,cancel)) return Cancelled(cancel) ? Interrupted : Conflict;
    } else {
        if (!cover) {
            if (auto error=FetchCover(item,fetched,cancel)) return error;
            cover=&fetched;
        } else if (!Verified(item,*cover)) return BadCover;
        DWORD n;
        if (!Directory(place.dir,false) || !poster.Start(place.dir,L"jpg") ||
            !WriteFile(poster.handle,cover->bytes.get(),cover->size,&n,nullptr) || n!=cover->size) return CannotSave;
    }
    if (!haveFile) {
        wchar_t resource[256];
        Resource(item,false,resource);
        Hash hash;
        Transfer sink{item.size,nullptr,asset.handle,&hash,received};
        if (auto error=Fetch(resource,sink,cancel)) return error;
        if (!hash.Match(item.sha256)) return Mismatch;
        if (Cancelled(cancel)) return Interrupted;
        if (!asset.Seal()) return CannotSave;
        if (!Recognized(asset.path)) return L"下载的文件不是有效的壁纸。";
    }
    if (Cancelled(cancel)) return Interrupted;
    if (!Directory(place.dir,false)) return CannotSave;
    if (!havePoster && (!poster.Seal() || !poster.Finish(place.poster))) return CannotSave;
    if (!haveFile && !asset.Finish(place.file)) {
        if (!havePoster) DeleteFileW(place.poster);
        return CannotSave;
    }
    if (received) InterlockedExchange(received,LONG(item.size));
    return nullptr;
}
}

const wchar_t* FetchCatalog(Catalog& out,volatile LONG* cancel) {
    out.count=0;
    Cover json;
    Transfer sink{MaxJson,&json};
    wchar_t path[128];
    StringCchPrintfW(path,ARRAYSIZE(path),L"%ls/catalog.json",Root);
    if (auto error=Fetch(path,sink,cancel)) return error;
    return Parse(json.bytes.get(),json.size,out) ? nullptr : Invalid;
}

const wchar_t* FetchCover(const Item& item,Cover& out,volatile LONG* cancel) {
    out={};
    if (!Valid(item)) return Invalid;
    Location place;
    for (bool portable : {true,false}) {
        if (Cancelled(cancel)) return Interrupted;
        if (!place.Open(item,portable,false)) continue;
        Reader in(place.poster);
        DWORD size=in.Size();
        if (!size || size>MaxCover) continue;
        Cover cached;
        cached.bytes.reset(new(std::nothrow) BYTE[size]);
        if (cached.bytes && ReadFile(in.handle,cached.bytes.get(),size,&cached.size,nullptr) &&
            cached.size==size && Verified(item,cached)) {
            out=std::move(cached);
            return nullptr;
        }
    }
    wchar_t path[256];
    Resource(item,true,path);
    Cover data;
    Transfer sink{MaxCover,&data};
    if (auto error=Fetch(path,sink,cancel)) return error;
    if (!Verified(item,data)) return BadCover;
    out=std::move(data);
    return nullptr;
}

bool Installed(const Item& item,wchar_t (&path)[1024],volatile LONG* cancel) {
    *path=0;
    if (!Valid(item)) return false;
    Location place;
    for (bool portable : {true,false}) {
        if (Cancelled(cancel)) return false;
        if (place.Open(item,portable,false) && Existing(item,place.file,false,cancel)) {
            StringCchCopyW(path,ARRAYSIZE(path),place.file);
            return true;
        }
    }
    return false;
}

const wchar_t* Download(const Item& item,wchar_t (&path)[1024],const Cover* cover,
                        volatile LONG* cancel,volatile LONG* received) {
    *path=0;
    if (received) InterlockedExchange(received,0);
    if (!Valid(item)) return Invalid;
    Location place;
    Stage asset;
    bool found=false;
    for (bool portable : {true,false}) {
        if (Cancelled(cancel)) return Interrupted;
        if (!place.Open(item,portable,false) || GetFileAttributesW(place.file)==INVALID_FILE_ATTRIBUTES) continue;
        if (!Existing(item,place.file,false,cancel)) return Cancelled(cancel) ? Interrupted : Conflict;
        found=true;
        break;
    }
    if (!found) {
        if (Cancelled(cancel)) return Interrupted;
        if (!(place.Open(item,true,true) && asset.Start(place.dir,item.extension)) &&
            !(place.Open(item,false,true) && asset.Start(place.dir,item.extension))) return CannotSave;
    }
    if (auto error=Save(item,place,asset,found,cover,cancel,received)) return error;
    StringCchCopyW(path,ARRAYSIZE(path),place.file);
    return nullptr;
}
}
