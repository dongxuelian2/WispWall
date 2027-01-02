#pragma once
#include <windows.h>

#define WISP_WIDEN_(s) L##s
#define WISP_WIDEN(s) WISP_WIDEN_(s)
#define WISP_VERSION WISP_WIDEN(WISPWALL_VERSION)

namespace update {
enum class State { Idle, Checking, Current, Available, Downloading, Failed, InstallFailed };
struct Status {
    State state;
    bool automatic;
    wchar_t version[40];
};
const Status& Get();
bool SetAutomatic(bool enabled);
void Check();
void Install();
constexpr UINT_PTR timer=4;
void Start(HWND owner);
void Tick();
}

// Called on the host thread once the verified archive has been unpacked.
bool RestartForUpdate(HANDLE executable);
