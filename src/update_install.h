#pragma once
#include "login.h"
#include "daily.h"

namespace update {
// Keep the restart hand-off independent of the user's login preferences.
// This structure is shared with the next release. Preserve its v1 layout.
struct Desktop {
    DWORD count;
    BOOL paused, global, visible;
    login::Saved rows[daily::monitors];
};
HANDLE UnpackVerified(HANDLE archive);
HANDLE Temporary();
bool Relaunch(HANDLE executable,const wchar_t* version,HANDLE single,const Desktop& desktop);
bool TakeOver(const wchar_t* argument,HANDLE& single,Desktop& desktop);
}
