#pragma once
#include <windows.h>

namespace online {
// The catalog allows parallel provider requests and one file transfer.
// A job's worker and UI each own a reference. The worker only posts numeric
// tokens, never pointers, so closing a window can drop a late result safely.
constexpr UINT finished = WM_APP + 81;
constexpr UINT progress = WM_APP + 82;
bool Allowed(const wchar_t* url);
bool Directory(wchar_t (&path)[MAX_PATH]);

struct Job {
    HWND window{};
    LONG token = 0, id = 0;
    bool download = false;
    wchar_t url[4096]{}, title[96]{}, path[MAX_PATH]{}, error[192]{};
    wchar_t* text = nullptr;
    volatile LONG received = 0, total = 0, done = 0;
    bool Start();
    void Cancel() { InterlockedExchange(&cancelled, 1); }
    void Release();
private:
    volatile LONG refs = 1, cancelled = 0;
    static DWORD WINAPI Worker(void*);
    bool Fetch();
    bool Fail(const wchar_t* why, DWORD code = 0);
};
}
