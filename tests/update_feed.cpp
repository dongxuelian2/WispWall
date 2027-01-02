#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <string>
#include "../src/update_feed.cpp"
#include "update_install.h"

namespace {
using namespace update;
constexpr wchar_t tagged[]=L"https://github.com/dongxuelian2/WispWall/releases/download/v1.10.3/WispWall-win-x64.zip.sha256";
constexpr char line[]="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  WispWall-win-x64.zip\r\n";
constexpr char json[]=R"({
  "draft":false,"prerelease":false,"tag_name":"v1.10.3",
  "body":"\u66f4\u65b0","assets":[{"name":"other"},{"name":"WispWall-win-x64.zip",
  "state":"uploaded","size":3,
  "browser_download_url":"https://github.com/dongxuelian2/WispWall/releases/download/v1.10.3/WispWall-win-x64.zip",
  "digest":"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}]})";
void Invalid(const char* from,const char* to) {
    std::string s=json;
    s.replace(s.find(from),strlen(from),to);
    Release r{};
    assert(!Parse(s.data(),DWORD(s.size()),r));
}
void Metadata() {
    assert(Newer(L"1.10.0",L"1.9.9") && Newer(L"1.0.0",L"0.99.99"));
    assert(!Newer(L"0.3.0",L"0.3.0") && !Newer(L"0.3.1",L"0.4.0"));
    for (auto bad:{L"",L"01.1.2",L"1..2",L"+1.1.2",L"1.1.",L"1.2",L"1.1.3-beta",L"65536.0.0",
                   L"1.10.2.3",L"2.3.4/other",L"1.2.3 "})
        assert(!Newer(bad,L"0.0.0") && !Newer(L"2.0.0",bad));
    Invalid("draft\":false","draft\":true");
    Invalid("prerelease\":false","prerelease\":true");
    Invalid("v1.10.3","v1.10.3-rc");
    Invalid("v1.10.3","v1.10.4");
    Invalid("v1.10.3","v1.10.3\\u0000oops");
    Invalid("github.com","github.com.invalid");
    Invalid("WispWall-win-x64.zip","WispWall-other.zip");
    Invalid("uploaded","uploading");
    Invalid("size\":3","size\":67108865");
    Invalid("size\":3","size\":0");
    Invalid("size\":3","size\":3.5");
    Invalid("sha256:","sha1:");
    Invalid("ba7816","qa7816");
    Invalid("ba7816","");
    Release r{};
    wchar_t version[40]{};
    assert(!Tagged(L"https://github.com/other/WispWall/releases/download/v1.10.3/WispWall-win-x64.zip.sha256",version));
    assert(!Tagged(L"https://github.com/dongxuelian2/WispWall/releases/download/v1.10.3-rc/WispWall-win-x64.zip.sha256",version));
    assert(Tagged(tagged,version) && !wcscmp(version,L"1.10.3"));
    assert(Checksum(line,sizeof(line)-1,version,r) && !r.size && !wcscmp(version,r.version));
    assert(!Checksum(line,sizeof(line)-1,L"1.11.0-rc",r));
    assert(!Checksum(line,sizeof(line)-4,version,r));
    assert(!Checksum(line,sizeof(line),version,r));
    for (unsigned pos:{0u,63u,64u,78u}) {
        std::string bad=line;
        bad[pos]='!';
        assert(!Checksum(bad.data(),DWORD(bad.size()),version,r));
    }
    const wchar_t *host,*path;
    assert(Redirect(L"https://release-assets.githubusercontent.com/path?a=b",host,path));
    assert(!wcscmp(host,L"release-assets.githubusercontent.com") && !wcscmp(path,L"/path?a=b"));
    for (auto bad:{L"http://objects.githubusercontent.com/download",L"https://objects.githubusercontent.com.evil/a",
                   L"https://release-assets.githubusercontent.com@evil/a",L"https://example.com/x",
                   L"https://objects.githubusercontent.com/path#test",L"https://objects.githubusercontent.com/\\x"})
        assert(!Redirect(bad,host,path));
}
const char* response;
int redirects;
BOOL WINAPI Send(HINTERNET,LPCWSTR,DWORD,LPVOID,DWORD,DWORD,DWORD_PTR) { return TRUE; }
BOOL WINAPI Receive(HINTERNET,LPVOID) { return TRUE; }
BOOL WINAPI Headers(HINTERNET,DWORD info,LPCWSTR,LPVOID out,LPDWORD size,LPDWORD) {
    if (info==WINHTTP_QUERY_LOCATION) {
        assert(redirects>0);
        auto url=redirects--==2 ? tagged : L"https://release-assets.githubusercontent.com/content";
        return SUCCEEDED(StringCbCopyW(static_cast<wchar_t*>(out),*size,url));
    }
    if (info==(WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER)) {
        *static_cast<DWORD*>(out)=3;
        return TRUE;
    }
    assert(info==(WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER));
    *static_cast<DWORD*>(out)=redirects ? 302 : 200;
    return TRUE;
}
BOOL WINAPI Read(HINTERNET,LPVOID buffer,DWORD,LPDWORD count) {
    *count=*response!=0;
    if (*count) *static_cast<char*>(buffer)=*response++;
    return TRUE;
}
void Offline(HANDLE file) {
    Metadata();
    auto& net=http::Network();
    assert(net.loaded);
    net.SendRequest=Send;
    net.ReceiveResponse=Receive;
    net.QueryHeaders=Headers;
    net.ReadData=Read;
    Release r{};
    response=line;
    redirects=2;
    assert(Latest(r) && redirects==0 && !wcscmp(r.version,L"1.10.3") && r.size==0);
    response="abc";
    redirects=1;
    assert(Download(r,file));
    response=json;
    assert(Latest(r) && !wcscmp(r.version,L"1.10.3") && r.size==3);
    for (auto body:{"ab","abcd","bad","abc"}) {
        assert(SetFilePointer(file,0,nullptr,FILE_BEGIN)==0 && SetEndOfFile(file));
        response=body;
        redirects=1;
        assert(Download(r,file)==(!strcmp(body,"abc")));
    }
    assert(!Download(r,file)); // never append to a non-empty archive
    assert(SetFilePointer(file,0,nullptr,FILE_BEGIN)==0 && SetEndOfFile(file));
    assert(SetFilePointer(file,32,nullptr,FILE_BEGIN)==32);
    response="abc";
    assert(Download(r,file) && GetFileSize(file,nullptr)==3);
}
}

int main(int argc,char** argv) {
    assert(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    wchar_t temp[MAX_PATH],name[MAX_PATH];
    assert(GetTempPathW(MAX_PATH,temp) && GetTempFileNameW(temp,L"Wsp",0,name));
    HANDLE file=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    assert(file!=INVALID_HANDLE_VALUE);
    bool published=argc==2 && !strcmp(argv[1],"--published");
    if (published || (argc==2 && !strcmp(argv[1],"--live"))) {
        update::Release r{};
        if (published) {
            using namespace update;
            char bytes[128];
            Body info{sizeof(bytes),bytes};
            wchar_t version[40]{};
            if (!Fetch(checksum,info,version) || !Checksum(bytes,info.used,version,r) ||
                wcscmp(r.version,WISP_VERSION)) { puts("Checksum check failed");return 1; }
        } else if (!update::Latest(r)) { printf("Latest failed (%lu)\n",GetLastError()); return 1; }
        printf("v%ls via %s\n",r.version,r.size ? "API" : "SHA-256 file");
        if (!update::Download(r,file)) { printf("Download failed (%lu)\n",GetLastError()); return 2; }
        printf("Verified SHA-256, %lu bytes\n",GetFileSize(file,nullptr));
        HANDLE extracted=update::UnpackVerified(file);
        assert(extracted);
        printf("Extracted %lu bytes\n",GetFileSize(extracted,nullptr));
        if (published) {
            HANDLE local=CreateFileW(L"WispWall.exe",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            assert(local!=INVALID_HANDLE_VALUE && SetFilePointer(extracted,0,nullptr,FILE_BEGIN)==0);
            BYTE a[4096],b[4096];
            DWORD m,n;
            do {
                assert(ReadFile(local,a,sizeof(a),&m,nullptr) && ReadFile(extracted,b,sizeof(b),&n,nullptr));
                assert(m==n && !memcmp(a,b,n));
            } while (n);
            CloseHandle(local);
            puts("Published executable matches this build");
        }
        CloseHandle(extracted);
    } else Offline(file);
    CloseHandle(file);
    RoUninitialize();
}
