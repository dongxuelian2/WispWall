// Run only in the disposable directory created by update_install.cmake.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "update.h"
#include "update_install.h"
#include <cassert>
#include <cwchar>

int wmain(int argc,wchar_t** argv) {
    using namespace update;
    HANDLE single=nullptr;
    Desktop snapshot{};
    if (argc==3 && !wcscmp(argv[1],L"--updated")) {
        if (!TakeOver(argv[2],single,snapshot)) return 1;
        assert(single && snapshot.count==1 && snapshot.paused && snapshot.global && snapshot.visible);
        assert(!wcscmp(snapshot.rows[0].path,L":pendulum") && snapshot.rows[0].fps==90);
        assert(WaitForSingleObject(single,0)==WAIT_OBJECT_0);
        CloseHandle(single);
        HANDLE done=CreateFileW(L"done",GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
        assert(done!=INVALID_HANDLE_VALUE);
        CloseHandle(done);
        return 0;
    }
    if (argc!=2 || wcscmp(argv[1],L"--fixture")) return 2;
    wchar_t path[MAX_PATH];
    assert(GetModuleFileNameW(nullptr,path,MAX_PATH) && wcsstr(path,L"\\fixture.exe"));
    single=CreateMutexW(nullptr,FALSE,nullptr);
    assert(single);
    snapshot.count=snapshot.paused=snapshot.global=snapshot.visible=1;
    wcscpy_s(snapshot.rows[0].path,1024,L":pendulum");
    snapshot.rows[0].fps=90;
    HANDLE archive=CreateFileW(L"fixture.zip",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    assert(archive!=INVALID_HANDLE_VALUE);
    HANDLE payload=UnpackVerified(archive);
    CloseHandle(archive);
    assert(payload);
    // A valid ZIP with an executable from a different release must roll back.
    assert(!Relaunch(payload,L"0.0.0",single,snapshot));
    assert(GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES);
    assert(Relaunch(payload,WISP_VERSION,single,snapshot));
    CloseHandle(payload);
    CloseHandle(single);
}
