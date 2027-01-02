// Exercise the production URL policy and download handling without any network.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <string>
#include "../src/online_fetch.cpp"

namespace {
// WinHTTP handles are real, but the send boundary and all response data
// are local. Exercise the worker without connecting to any wallpaper site.
DWORD attempts,failures,reason,statusCode,reads,isolated;
decltype(&WinHttpSetOption) originalSetOption;
BOOL WINAPI SetOption(HINTERNET h,DWORD flag,LPVOID value,DWORD size) {
#ifdef WINHTTP_OPTION_DISABLE_GLOBAL_POOLING
    if(flag==WINHTTP_OPTION_DISABLE_GLOBAL_POOLING) {
        assert(size==sizeof(BOOL) && *static_cast<BOOL*>(value));
        ++isolated;
    }
#endif
    return originalSetOption(h,flag,value,size);
}
BOOL WINAPI SocketError(HINTERNET,DWORD flag,LPVOID value,LPDWORD size) {
    assert(flag==WINHTTP_OPTION_EXTENDED_ERROR && *size==sizeof(DWORD));
    *static_cast<DWORD*>(value)=WSAECONNREFUSED;
    return TRUE;
}
BOOL WINAPI Send(HINTERNET,LPCWSTR,DWORD,LPVOID,DWORD,DWORD,DWORD_PTR) {
    if (++attempts>failures) return TRUE;
    SetLastError(reason);
    return FALSE;
}
BOOL WINAPI Receive(HINTERNET,LPVOID) { return TRUE; }
BOOL WINAPI Headers(HINTERNET,DWORD info,LPCWSTR,LPVOID out,LPDWORD,LPDWORD) {
    if (info!=(WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER)) return FALSE;
    *static_cast<DWORD*>(out)=statusCode;
    return TRUE;
}
BOOL WINAPI Read(HINTERNET,LPVOID buffer,DWORD,LPDWORD n) {
    *n=reads++ ? 0 : 2;
    if (*n) memcpy(buffer,"ok",2);
    return TRUE;
}
void CheckSearch(DWORD code,DWORD failCount,DWORD status,DWORD expectedAttempts,bool success) {
    attempts=reads=isolated=0;
    reason=code;
    failures=failCount;
    statusCode=status;
    auto job=new online::Job;
    StringCchCopyW(job->url,ARRAYSIZE(job->url),L"https://www.desktophut.com/search/fgo");
    assert(job->Start());
    for(int i=0;i<500 && !InterlockedCompareExchange(&job->done,0,0);++i) Sleep(10);
    assert(job->done==(success ? 1 : -1) && attempts==expectedAttempts);
#ifdef WINHTTP_OPTION_DISABLE_GLOBAL_POOLING
    assert(isolated==expectedAttempts-1);
#endif
    if(!success && code==ERROR_WINHTTP_CANNOT_CONNECT)
        assert(!wcscmp(job->error,L"连接被拒绝 (12029)"));
    if(success) assert(job->text && !wcscmp(job->text,L"ok") && !job->error[0]);
    else assert(job->error[0] && !job->text);
    job->Release();
}

// Simulate WinHTTP's decompressed stream. A compressed Content-Length
// need not be equal to the number of bytes returned by ReadData.
std::string payload;
DWORD offset,advertised;
BOOL WINAPI BodyHeaders(HINTERNET,DWORD info,LPCWSTR,LPVOID out,LPDWORD,LPDWORD) {
    if (info==(WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER)) *static_cast<DWORD*>(out)=200;
    else if (info==(WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER) && advertised)
        *static_cast<DWORD*>(out)=advertised;
    else return FALSE;
    return TRUE;
}
BOOL WINAPI BodyRead(HINTERNET,LPVOID buffer,DWORD room,LPDWORD n) {
    assert(room && room<=65536);
    *n=static_cast<DWORD>(payload.size())-offset;
    if (*n>8173) *n=8173;
    if (*n>room) *n=room;
    memcpy(buffer,payload.data()+offset,*n);
    offset+=*n;
    return TRUE;
}
void CheckBody(DWORD length,const wchar_t* expectedError=nullptr,
               const wchar_t* url=L"https://motionbgs.com/search?q=fixture") {
    offset=failures=0;
    advertised=length;
    auto job=new online::Job;
    StringCchCopyW(job->url,ARRAYSIZE(job->url),url);
    assert(job->Start());
    for(int i=0;i<500 && !InterlockedCompareExchange(&job->done,0,0);++i) Sleep(10);
    if (expectedError) {
        assert(job->done==-1 && !job->text && !wcscmp(job->error,expectedError));
    } else {
        assert(job->done==1 && job->text && offset==payload.size());
        if (!offset) {
            assert(!*job->text);
            job->Release();
            return;
        }
        std::wstring expected(payload.size(),0);
        int count=MultiByteToWideChar(CP_UTF8,0,payload.data(),offset,expected.data(),offset);
        assert(count>0);
        expected.resize(count);
        assert(expected==job->text);
    }
    job->Release();
}
void TestBodies() {
    using namespace online;
    auto& net=Network();
    net.QueryHeaders=BodyHeaders;
    net.ReadData=BodyRead;
    // Compare retained UTF-8 scratch capacity during conversion. The existing
    // stack buffer and the final UTF-16 result are common to both paths.
    ResponseBody body;
    memset(body.block,'a',sizeof(body.block));
    constexpr struct {DWORD size,header,expectedHeap;} samples[]={
        {38161,0,0}, {65536,65536,0}, {65537,0,131072},
        {174925,19000,262144}, {maxText,0,maxText}
    };
    for (auto [size,header,expectedHeap] : samples) {
        payload.assign(size,'a');
        if (size>65537) payload.replace(65535,4,"\xf0\x9f\x8c\x8c"); // split a code point at 64 KiB
        CheckBody(header);
        while (body.capacity<size) assert(body.Grow());
        DWORD heap=body.bytes==body.block ? 0 : body.capacity;
        assert(heap==expectedHeap);
        std::printf("UTF-8 bytes %lu, scratch heap %lu -> %lu bytes\n",size,maxText,heap);
    }
    assert(!body.Grow());
    payload.push_back('x');
    CheckBody(12,L"资源超出大小限制。");
    payload.assign("x\0y",3);
    CheckBody(3,L"站点返回的内容无效。");
    payload.clear();
    CheckBody(0,L"站点返回的资源不完整。");
    const auto emptyList=L"https://safebooru.org/index.php?page=dapi&s=post&q=index&json=1";
    CheckBody(0,nullptr,emptyList);
    CheckBody(42,L"站点返回的资源不完整。",emptyList);
    CheckBody(0,L"站点返回的资源不完整。",L"https://safebooru.org/images/1/example.jpg");
}
}

int main() {
    using namespace online;
    assert(Allowed(L"https://motionbgs.com/dl/4k/1234/"));
    assert(Allowed(L"https://media.desktophut.com/previews/wallpaper.mp4"));
    assert(Allowed(L"https://wallhaven.cc/api/v1/search?categories=111&purity=100"));
    for(auto host:{L"wallpapers.com",L"wallpaperwaves.com",L"dl.wallpaperwaves.com",
                   L"livewallpapers4free.com",L"anibg.com",L"konachan.net",L"safebooru.org",
                   L"images-api.nasa.gov",L"images.nasa.gov",L"images-assets.nasa.gov"}) {
        std::wstring site=std::wstring(L"https://")+host;
        assert(Allowed((site+L"/example").c_str()));
        assert(!Allowed((site+L".invalid/example").c_str()));
        assert(!Allowed((site+L"@example.invalid/").c_str()));
    }
    assert(Allowed(L"https://media.wallpaperengine.space/wallpapers/v1/rain-day-night.mp4"));
    assert(!Allowed(L"https://media.wallpaperengine.space/wallpapers/v1/../../other.mp4"));
    assert(!Allowed(L"https://media.wallpaperengine.space/wallpapers/v1/site.js"));
    assert(!Allowed(L"https://media.wallpaperengine.space/wallpapers/v1/sky.mp4?other=1"));
    assert(!Allowed(L"https://media.wallpaperengine.space/collections/sky.mp4"));
    for (auto url:{L"file:///video.mp4",L"http://motionbgs.com/path",
                  L"https://motionbgs.com@foo.org/",L"https://motionbgs.com.org/x",
                  L"https://motionbgs.com:8080/file",L"https://motionbgs.com\\@foo.org/x",
                  L"https://wallhaven.cc/\tbad",L"https://localhost/test"}) assert(!Allowed(url));
    wchar_t a[108],b[108];
    BaseName(a,L"..\\folder//file:bad\t?.",L"https://motionbgs.com/dl/4k/1234/?a=1");
    BaseName(b,L"folderfilebad",L"https://motionbgs.com/dl/4k/1234/?a=2");
    assert(!wcscmp(a,b) && !wcspbrk(a,L"<>:|/\\?*"));
    BaseName(b,L"folderfilebad",L"https://motionbgs.com/dl/4k/1235/");
    assert(wcscmp(a,b));
    BaseName(a,L"Sky",L"https://wallpaperwaves.com/ww2-download.php?post=123");
    BaseName(b,L"Sky",L"https://wallpaperwaves.com/ww2-download.php?post=456");
    assert(wcscmp(a,b));
    wchar_t path[MAX_PATH];
    {
        Partial temp;
        assert(temp.Open());
        StringCchCopyW(path,MAX_PATH,temp.tmp);
        const char bad[]="<html>Site error</html>";
        DWORD written=0;
        assert(WriteFile(temp.file,bad,sizeof(bad),&written,nullptr));
        assert(!temp.Type());
        const char mp4[]="\0\0\0\x18" "ftypisom\0\0\0\1";
        assert(SetFilePointer(temp.file,0,nullptr,FILE_BEGIN)==0);
        assert(WriteFile(temp.file,mp4,sizeof(mp4),&written,nullptr));
        assert(!wcscmp(temp.Type(),L"mp4"));
    }
    assert(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES);
    auto job=new(std::nothrow) Job;
    StringCchCopyW(job->url,4096,L"https://somewhere.invalid/test");
    assert(!job->Start() && job->error[0]);
    job->Release();
    auto& net=Network();
    assert(net.loaded);
    originalSetOption=net.SetOption;
    net.SetOption=SetOption;
    net.QueryOption=SocketError;
    net.SendRequest=Send;
    net.ReceiveResponse=Receive;
    net.QueryHeaders=Headers;
    net.ReadData=Read;
    CheckSearch(ERROR_WINHTTP_CANNOT_CONNECT,1,200,2,true);
    CheckSearch(ERROR_WINHTTP_CANNOT_CONNECT,2,200,2,false);
    CheckSearch(ERROR_WINHTTP_CONNECTION_ERROR,3,200,2,false);
    CheckSearch(ERROR_WINHTTP_SECURE_FAILURE,1,200,1,false);
    CheckSearch(0,0,429,1,false);
    TestBodies();
    return 0;
}
