// Exercise the production URL policy and download handling without any network.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include "../src/online_fetch.cpp"

int main() {
    using namespace online;
    assert(Allowed(L"https://motionbgs.com/dl/4k/1234/"));
    assert(Allowed(L"https://media.desktophut.com/previews/wallpaper.mp4"));
    assert(Allowed(L"https://wallhaven.cc/api/v1/search?categories=111&purity=100"));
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
    return 0;
}
