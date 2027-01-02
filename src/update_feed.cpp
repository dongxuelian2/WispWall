#include "update_feed.h"
#include "http.h"
#include <bcrypt.h>
#include <roapi.h>
#include <strsafe.h>
#ifdef __MINGW32__
// MinGW specializes IReference twice for the same type (boolean and BYTE).
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <memory>
#include <new>

namespace update {
namespace {
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Ref=Microsoft::WRL::Wrappers::HStringReference;
constexpr DWORD maxJson=128*1024, maxZip=64*1024*1024;
constexpr wchar_t package[]=L"WispWall-win-x64.zip";
constexpr wchar_t site[]=L"https://github.com";
constexpr wchar_t checksum[]=L"/dongxuelian2/WispWall/releases/latest/download/WispWall-win-x64.zip.sha256";

// Canonical numeric triples only. Pack three 16-bit version components for comparison.
bool Version(const wchar_t* p,ULONGLONG& value) {
    value=0;
    for (unsigned i=0;i<3;++i) {
        if (!p || *p<L'0' || *p>L'9') return false;
        unsigned n=0;
        do {
            n=n*10+(*p++-L'0');
            if (n>65535) return false;
        } while (n && *p>=L'0' && *p<=L'9');
        value=(value<<16)|n;
        if (i<2 && *p++!=L'.') return false;
    }
    return !*p;
}
bool Url(const Release& r,wchar_t (&url)[192]) {
    ULONGLONG unused;
    return !r.version[ARRAYSIZE(r.version)-1] && Version(r.version,unused) &&
        SUCCEEDED(StringCchPrintfW(url,ARRAYSIZE(url),L"%ls/dongxuelian2/WispWall/releases/download/v%ls/%ls",
                                   site,r.version,package));
}
bool Field(IJsonObject* object,const wchar_t* key,HString& value) {
    if (FAILED(object->GetNamedString(Ref(key).Get(),value.GetAddressOf()))) return false;
    UINT32 length;
    auto p=value.GetRawBuffer(&length);
    return length && length==wcslen(p);
}
bool Match(IJsonObject* object,const wchar_t* key,const wchar_t* expected) {
    HString value;
    return Field(object,key,value) && !wcscmp(value.GetRawBuffer(nullptr),expected);
}
bool Digest(const wchar_t* p,BYTE (&out)[32]) {
    if (wcslen(p)!=64) return false;
    constexpr auto digits=L"0123456789abcdef";
    for (auto& byte:out) {
        auto hi=wcschr(digits,*p++),lo=wcschr(digits,*p++);
        if (!hi || !lo) return false;
        byte=BYTE((hi-digits)*16+(lo-digits));
    }
    return true;
}
// Bind the checksum to the exact tag selected by GitHub's latest-release redirect.
bool Tagged(const wchar_t* url,wchar_t* version) {
    constexpr wchar_t prefix[]=L"https://github.com/dongxuelian2/WispWall/releases/download/v";
    if (wcsncmp(url,prefix,ARRAYSIZE(prefix)-1)) return false;
    auto start=url+ARRAYSIZE(prefix)-1;
    auto end=wcschr(start,L'/');
    ULONGLONG unused;
    return end && !wcscmp(end,L"/WispWall-win-x64.zip.sha256") && end-start<40 &&
           SUCCEEDED(StringCchCopyNW(version,40,start,end-start)) && Version(version,unused);
}
bool Checksum(const char* body,DWORD size,const wchar_t* version,Release& result) {
    wchar_t line[129];
    if (!size || size>128 || memchr(body,0,size)) return false;
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,body,size,line,128);
    if (!n) return false;
    if (line[n-1]==L'\n') --n;
    if (n && line[n-1]==L'\r') --n;
    line[n]=0;
    ULONGLONG unused;
    if (n<66 || line[64]!=L' ' || line[65]!=L' ' || wcscmp(line+66,package) ||
        !Version(version,unused)) return false;
    line[64]=0;
    Release r{};
    if (!Digest(line,r.sha256) || FAILED(StringCchCopyW(r.version,40,version))) return false;
    result=r;
    return true;
}
bool Parse(const char* body,DWORD size,Release& result) {
    if (!size || size>maxJson || memchr(body,0,size)) return false;
    std::unique_ptr<wchar_t[]> text(new(std::nothrow) wchar_t[size+1]);
    int n=text ? MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,body,size,text.get(),size) : 0;
    if (!n) return false;
    text[n]=0;
    ComPtr<IJsonValueStatics> parser;
    ComPtr<IJsonValue> root;
    ComPtr<IJsonObject> object;
    ComPtr<IJsonArray> assets;
    HString tag;
    boolean flag;
    if (FAILED(RoGetActivationFactory(Ref(RuntimeClass_Windows_Data_Json_JsonValue).Get(),IID_PPV_ARGS(&parser))) ||
        FAILED(parser->Parse(Ref(text.get(),n).Get(),&root)) || FAILED(root->GetObject(&object)) ||
        FAILED(object->GetNamedBoolean(Ref(L"draft").Get(),&flag)) || flag ||
        FAILED(object->GetNamedBoolean(Ref(L"prerelease").Get(),&flag)) || flag ||
        !Field(object.Get(),L"tag_name",tag) || FAILED(object->GetNamedArray(Ref(L"assets").Get(),&assets))) return false;
    Release r{};
    wchar_t url[192];
    auto version=tag.GetRawBuffer(nullptr);
    if (*version!=L'v' || FAILED(StringCchCopyW(r.version,ARRAYSIZE(r.version),version+1)) || !Url(r,url)) return false;
    for (unsigned i=0;i<64;++i) {
        ComPtr<IJsonObject> item;
        if (FAILED(assets->GetObjectAt(i,&item))) break;
        if (!Match(item.Get(),L"name",package)) continue;
        HString digest;
        double bytes;
        if (!Match(item.Get(),L"state",L"uploaded") || !Match(item.Get(),L"browser_download_url",url) ||
            FAILED(item->GetNamedNumber(Ref(L"size").Get(),&bytes)) ||
            !(bytes>=1 && bytes<=maxZip && bytes==DWORD(bytes)) ||
            !Field(item.Get(),L"digest",digest)) return false;
        auto hash=digest.GetRawBuffer(nullptr);
        if (wcsncmp(hash,L"sha256:",7) || !Digest(hash+7,r.sha256)) return false;
        r.size=DWORD(bytes);
        result=r;
        return true;
    }
    return false;
}

// A package may redirect once from the official release URL to GitHub's CDN.
// Neither API responses nor catalog content can select a different repository.
bool Redirect(const wchar_t* url,const wchar_t*& host,const wchar_t*& path) {
    if (_wcsnicmp(url,L"https://",8)) return false;
    for (auto p=url+8;*p;++p) if (*p<=32 || *p>=127 || *p==L'\\' || *p==L'#') return false;
    for (auto name:{L"release-assets.githubusercontent.com",L"objects.githubusercontent.com"}) {
        auto len=wcslen(name);
        if (!_wcsnicmp(url+8,name,len) && url[8+len]==L'/') {
            host=name;
            path=url+8+len;
            return true;
        }
    }
    return false;
}
struct Body {
    DWORD limit;
    char* text;
    HANDLE output=nullptr;
    DWORD used=0;
    BCRYPT_HASH_HANDLE hash=nullptr;
    ~Body() { if (hash) BCryptDestroyHash(hash); }
    bool Append(BYTE* bytes,DWORD n) {
        if (n>limit-used) return false;
        DWORD written;
        if (text) memcpy(text+used,bytes,n);
        else if (BCryptHashData(hash,bytes,n,0)<0 || !WriteFile(output,bytes,n,&written,nullptr) || written!=n)
            return false;
        used+=n;
        return true;
    }
};
bool Fetch(const wchar_t* asset,Body& body,wchar_t* version=nullptr) {
    auto& net=http::Network();
    if (!net.loaded) return false;
    http::Handle session{net.Open(http::agent,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if (!session || !net.SetTimeouts(session,5000,8000,8000,15000)) return false;
    auto host=asset ? L"github.com" : L"api.github.com";
    auto path=asset ? asset : L"/repos/dongxuelian2/WispWall/releases/latest";
    wchar_t location[4096];
    for (int hop=0;hop<=2;++hop) {
        http::Handle server{net.Connect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0)};
        http::Handle req{server ? net.OpenRequest(server,L"GET",path,nullptr,nullptr,nullptr,
                          WINHTTP_FLAG_SECURE|WINHTTP_FLAG_ESCAPE_DISABLE) : nullptr};
        DWORD flags=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        DWORD status,n=sizeof(status);
        if (!req || !net.SetOption(req,WINHTTP_OPTION_DISABLE_FEATURE,&flags,sizeof(flags)) ||
            !net.SendRequest(req,nullptr,0,nullptr,0,0,0) || !net.ReceiveResponse(req,nullptr) ||
            !net.QueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&n,nullptr))
            return false;
        if (asset && hop<=(version ? 1 : 0) &&
            (status==301 || status==302 || status==303 || status==307 || status==308)) {
            n=sizeof(location);
            if (!net.QueryHeaders(req,WINHTTP_QUERY_LOCATION,nullptr,location,&n,nullptr)) return false;
            if (version && !hop) {
                if (!Tagged(location,version)) return false;
                path=location+wcslen(site);
            } else if (!Redirect(location,host,path)) return false;
            continue;
        }
        if (status!=200 || (version && !hop)) return false;
        DWORD length=0;
        n=sizeof(length);
        if (body.output && net.QueryHeaders(req,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,
                                            nullptr,&length,&n,nullptr)) {
            if (!length || length>body.limit) return false;
            body.limit=length;
        }
        BYTE buffer[32768];
        while (net.ReadData(req,buffer,sizeof(buffer),&n)) {
            if (!n) return body.used!=0 && (!length || length==body.used);
            if (!body.Append(buffer,n)) return false;
        }
        return false;
    }
    return false;
}
}

bool Newer(const wchar_t* candidate,const wchar_t* installed) {
    ULONGLONG a,b;
    return Version(candidate,a) && Version(installed,b) && a>b;
}
bool Latest(Release& release) {
    // Prefer the tiny release asset. REST's anonymous request budget is shared
    // by everybody behind the same proxy. Use it only if the checksum is unavailable.
    char line[128];
    wchar_t version[40]{};
    Body info{sizeof(line),line};
    if (Fetch(checksum,info,version) && Checksum(line,info.used,version,release)) return true;
    std::unique_ptr<char[]> text(new(std::nothrow) char[maxJson]);
    Body json{maxJson,text.get()};
    return text && Fetch(nullptr,json) && Parse(text.get(),json.used,release);
}
bool Download(const Release& release,HANDLE output) {
    wchar_t url[192];
    Body zip{release.size ? release.size : maxZip,nullptr,output};
    BYTE digest[32];
    LARGE_INTEGER length{};
    if (release.size>maxZip || !Url(release,url) ||
        !GetFileSizeEx(output,&length) || length.QuadPart || !SetFilePointerEx(output,{},nullptr,FILE_BEGIN) ||
        BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&zip.hash,nullptr,0,nullptr,0,0)<0) return false;
    return Fetch(url+wcslen(site),zip) && (!release.size || zip.used==release.size) &&
           BCryptFinishHash(zip.hash,digest,sizeof(digest),0)>=0 && !memcmp(digest,release.sha256,sizeof(digest));
}
}
