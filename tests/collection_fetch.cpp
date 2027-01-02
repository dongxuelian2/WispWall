#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <string>
#include <cstdio>
#include "../src/collection_fetch.cpp"
#include "point_scene.h"

namespace {
using namespace collection;
constexpr char indexJson[] = R"({"version":1,"items":[{"id":"test-scene","version":1,"title":"测试图","description":"点阵场景","extension":"wwp","size":1234,"sha256":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","coverSha256":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}]})";

void Fields(Catalog& out) {
    auto valid=[&](const std::string& text) {
        return Parse(reinterpret_cast<const BYTE*>(text.data()),DWORD(text.size()),out);
    };
    assert(valid(indexJson) && out.count==1 && !wcscmp(out.items[0].title,L"测试图"));
    assert(valid(R"({"version":1,"items":[]})") && !out.count);
    auto bad=[&](const char* before,const std::string& after) {
        std::string s=indexJson;
        s.replace(s.find(before),strlen(before),after);
        assert(!valid(s) && !out.count);
    };
    bad("version\":1","version\":2");
    bad("version\":1,\"title","version\":0,\"title");
    bad("version\":1,\"title","version\":1.5,\"title");
    for (auto id:{"../escape","http://host","a?b","a#b","_private","Bad","aux","id\\u0000ok","a\\\\b","%2e"})
        bad("test-scene",id);
    bad("test-scene",std::string(64,'x'));
    for (auto title:{"","../escape","笔记:一","CON.jpg","x\\u202ey","b\\u0000c","x ",".folder","a\\n"})
        bad("测试图",title);
    bad("测试图",std::string(81,'x'));
    bad("点阵场景",std::string(241,'x'));
    bad("点阵场景",std::string(1,char(0xff)));
    for (auto ext:{"html","exe","dll","bat","com","lnk","ps1","js","jpg.png",".gif","WWP","zip"})
        bad("wwp",ext);
    for (auto size:{"0","-1","1.5","8388609","\"123\"","1e22"}) bad("1234",size);
    bad("ba7816","ba781");
    bad("coverSha256\":\"b","coverSha256\":\"x");
    bad("}]","},null]");
    std::string s=indexJson;
    bad("}]","},"+s.substr(s.find("[{")+1,s.size()-s.find("[{")-2));
    assert(valid(indexJson));
    Item item=out.items[0];
    assert(Limit(L"hlsl")==262144 && Limit(L"gif")==128*MiB && Limit(L"mp4")==1024*MiB);
    for(auto& c:item.title) c=L'x';
    assert(!Valid(item));
    wchar_t unc[]=L"\\\\host\\share", escape[]=L"C:\\..\\Windows";
    assert(!Directory(unc,false) && !Directory(escape,false));
}

// Stub only the transport. Catalog parsing, hashing, local paths, file operations
// and ResolveSource run exactly as they do on the background worker.
std::string body;
DWORD offset, status=200, requests;
bool declareSize=true;
volatile LONG* cancelRead=nullptr;
std::wstring resource;
decltype(&WinHttpOpenRequest) openRequest;
HINTERNET WINAPI Open(HINTERNET conn,LPCWSTR verb,LPCWSTR path,LPCWSTR version,LPCWSTR referrer,
                      LPCWSTR* types,DWORD flags) {
    assert(!wcscmp(verb,L"GET") && flags==WINHTTP_FLAG_SECURE);
    resource=path;
    return openRequest(conn,verb,path,version,referrer,types,flags);
}
BOOL WINAPI Send(HINTERNET,LPCWSTR,DWORD,LPVOID,DWORD,DWORD,DWORD_PTR) {
    offset=0;
    ++requests;
    return TRUE;
}
BOOL WINAPI Receive(HINTERNET,LPVOID) { return TRUE; }
BOOL WINAPI Headers(HINTERNET,DWORD info,LPCWSTR,LPVOID out,LPDWORD,LPDWORD) {
    if (info==(WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER)) {
        if (!declareSize) return FALSE;
        *static_cast<DWORD*>(out)=DWORD(body.size());
    } else {
        assert(info==(WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER));
        *static_cast<DWORD*>(out)=status;
    }
    return TRUE;
}
BOOL WINAPI Read(HINTERNET,LPVOID buffer,DWORD capacity,LPDWORD count) {
    DWORD n=DWORD(body.size())-offset;
    if (n>capacity) n=capacity;
    if (n>20003) n=20003;
    memcpy(buffer,body.data()+offset,n);
    offset+=n;
    *count=n;
    if (cancelRead && n) InterlockedExchange(cancelRead,1);
    return TRUE;
}
void Digest(std::string& data,wchar_t (&text)[65]) {
    BYTE digest[32];
    assert(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<BYTE*>(data.data()),
                      ULONG(data.size()),digest,sizeof(digest))>=0);
    for(unsigned i=0;i<32;++i) swprintf(text+2*i,3,L"%02x",unsigned(digest[i]));
}

void Staging(const wchar_t* dir) {
    wchar_t name[1024];
    for (auto extension : {L"wwp",L"jpg"}) {
        Stage part;
        assert(part.Start(dir,extension));
        DWORD n;
        assert(WriteFile(part.handle,"test",4,&n,nullptr) && n==4);
        // Simulate process shutdown: Windows closes the handle, but no
        // destructor has run yet. No orphaned partial may remain.
        assert(CloseHandle(std::exchange(part.handle,INVALID_HANDLE_VALUE)));
        assert(GetFileAttributesW(part.path)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND);
        *part.path=0;
    }
    Stage existing;
    DWORD n;
    assert(existing.Start(dir,L"jpg") && WriteFile(existing.handle,"old",3,&n,nullptr) && existing.Seal());
    {
        Stage incoming;
        assert(incoming.Start(dir,L"jpg") && WriteFile(incoming.handle,"next",4,&n,nullptr) && incoming.Seal());
        assert(SUCCEEDED(StringCchCopyW(name,ARRAYSIZE(name),incoming.path)));
        assert(!incoming.Finish(existing.path));
    }
    assert(GetFileAttributesW(name)==INVALID_FILE_ATTRIBUTES && Reader(existing.path).Size()==3);
}

void Offline(Catalog& out) {
    auto& net=http::Network();
    assert(net.loaded);
    openRequest=net.OpenRequest;
    net.OpenRequest=Open;
    net.SendRequest=Send;
    net.ReceiveResponse=Receive;
    net.QueryHeaders=Headers;
    net.ReadData=Read;
    body=indexJson;
    status=302;
    assert(FetchCatalog(out) && !out.count);
    status=200;
    assert(!FetchCatalog(out) && out.count==1);
    assert(resource==L"/dongxuelian2/WispWall-Collection/main/catalog.json");
    Item item=out.items[0];
    Cover cover;
    assert(FetchCover(item,cover) && !cover.size);
    assert(resource==L"/dongxuelian2/WispWall-Collection/main/wallpapers/test-scene/1/cover.jpg");
    body.assign(MaxCover+1,'x');
    Digest(body,item.coverSha256);
    assert(FetchCover(item,cover) && !cover.size);
    Reader jpg(L"examples\\covers\\pendulum.jpg");
    assert(jpg.handle!=INVALID_HANDLE_VALUE);
    body.resize(GetFileSize(jpg.handle,nullptr));
    DWORD n;
    assert(ReadFile(jpg.handle,body.data(),DWORD(body.size()),&n,nullptr) && n==body.size());
    Digest(body,item.coverSha256);
    assert(!FetchCover(item,cover) && cover.size==body.size());
    // Unpredictable title so a test never touches an existing download.
    GUID id;
    assert(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id,item.title,ARRAYSIZE(item.title)));
    point_scene::Header header{{'W','W','P','1'},4096,3,0,12,0,1,1,2,400,.001f};
    std::string raw(reinterpret_cast<const char*>(&header),sizeof(header));
    raw.append(header.count*point_scene::Stride,'\0');
    raw+="abc";
    item.size=DWORD(raw.size());
    Digest(raw,item.sha256);
    Location dest;
    assert(dest.Open(item,true,true) && GetFileAttributesW(dest.file)==INVALID_FILE_ATTRIBUTES);
    Staging(dest.dir);
    wchar_t path[1024];
    volatile LONG cancel=1,progress=0;
    auto before=requests;
    assert(Download(item,path,&cover,&cancel,&progress) && !*path && !progress && requests==before);
    cancel=0;
    body=raw;
    cancelRead=&cancel;
    assert(Download(item,path,&cover,&cancel,&progress)==Interrupted && !*path && progress>0 &&
           DWORD(progress)<item.size && GetFileAttributesW(dest.file)==INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW(dest.poster)==INVALID_FILE_ATTRIBUTES);
    cancelRead=nullptr;
    cancel=0;
    before=requests;
    cover.bytes[0]^=1;
    assert(Download(item,path,&cover) && requests==before);
    cover.bytes[0]^=1;
    body[0]='X';
    assert(Download(item,path,&cover) && !*path && !Installed(item,path));
    assert(resource==L"/dongxuelian2/WispWall-Collection/main/wallpapers/test-scene/1/test-scene.wwp");
    Item damaged=item;
    Digest(body,damaged.sha256);
    assert(Download(damaged,path,&cover) && !Installed(damaged,path));
    declareSize=false;
    body.pop_back();
    assert(Download(item,path,&cover));
    body=raw+"X";
    assert(Download(item,path,&cover));
    assert(GetFileAttributesW(dest.file)==INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW(dest.poster)==INVALID_FILE_ATTRIBUTES);
    body=raw;
    assert(!Download(item,path,&cover,&cancel,&progress) && DWORD(progress)==item.size);
    assert(!wcscmp(path,dest.file) && Installed(item,path) && Existing(item,dest.poster,true,nullptr));
    before=requests;
    Cover cached;
    assert(!FetchCover(item,cached) && requests==before && cached.size==cover.size &&
           !memcmp(cover.bytes.get(),cached.bytes.get(),cover.size));
    assert(!Download(item,path) && requests==before);
    // Same short tag, different complete digest. Reject without replacing it.
    auto collision=item;
    collision.sha256[9]=collision.sha256[9]==L'a' ? L'b' : L'a';
    assert(Download(collision,path) && !*path && requests==before && Installed(item,path));
    collision=item;
    collision.coverSha256[9]=collision.coverSha256[9]==L'a' ? L'b' : L'a';
    assert(Download(collision,path) && !*path && requests==before && Existing(item,dest.poster,true,nullptr));
    assert(DeleteFileW(dest.file) && DeleteFileW(dest.poster));
    assert(!Installed(item,path));
}
}

int main() {
    assert(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    Catalog out;
    Fields(out);
    Offline(out);
    RoUninitialize();
    puts("Collection catalog, cancellation, streamed SHA-256, WWP validation and no-overwrite checks passed.");
}
