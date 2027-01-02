#pragma once
#include "update.h"
#include <winhttp.h>

namespace http {
constexpr auto agent=L"WispWall/" WISP_VERSION L" (https://github.com/dongxuelian2/WispWall)";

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
inline BOOL CALLBACK LoadHttp(PINIT_ONCE,void* p,void**) {
    static_cast<Http*>(p)->Load();
    return TRUE;
}
inline Http& Network() {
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
}
