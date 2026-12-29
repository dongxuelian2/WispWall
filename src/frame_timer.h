#pragma once
#include <windows.h>

// A one-shot, auto-reset timer. Use the UI message queue only for delivery,
// not its coarse WM_TIMER clock. Never change the global timer resolution.
class FrameTimer {
    HANDLE timer = nullptr, wait = nullptr;
    HWND window = nullptr;
    static void CALLBACK Tick(void* context, BOOLEAN) {
        auto self = static_cast<FrameTimer*>(context);
        PostMessageW(self->window, WM_TIMER, 1, 0);
    }
public:
    void Stop() {
        if (timer) CancelWaitableTimer(timer);
        if (wait) UnregisterWaitEx(wait,INVALID_HANDLE_VALUE);
        if (timer) CloseHandle(timer);
        timer = wait = nullptr;
        if (window) KillTimer(window,1);
        window = nullptr;
    }
    ~FrameTimer() { Stop(); }
    HRESULT Arm(HWND w, double seconds) {
        if (!window) {
            window = w;
            timer = CreateWaitableTimerExW(nullptr,nullptr,0x2 /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
            if (timer && !RegisterWaitForSingleObject(&wait,timer,Tick,this,INFINITE,WT_EXECUTEINWAITTHREAD)) {
                CloseHandle(timer);
                timer = nullptr;
            }
        }
        if (!timer) return SetTimer(w,1,UINT(seconds*1000+.5),nullptr) ? S_OK : E_FAIL;
        LARGE_INTEGER deadline;
        deadline.QuadPart = -1 - LONGLONG(seconds*10000000);
        return SetWaitableTimer(timer,&deadline,0,nullptr,nullptr,FALSE) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
};
