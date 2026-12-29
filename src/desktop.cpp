#include "desktop.h"

namespace {

struct Host {
    HWND parent;
    HWND insertAfter; // Icon view on raised desktops, HWND_TOP inside a legacy WorkerW.
};

DWORD Owner(HWND window) {
    DWORD pid = 0;
    if (window) GetWindowThreadProcessId(window, &pid);
    return pid;
}

HWND Progman() {
    DWORD shell = Owner(GetShellWindow());
    HWND root = FindWindowW(L"Progman", nullptr);
    return shell && Owner(root) == shell ? root : nullptr;
}

Host FindHost(HWND root) {
    if (!root) return {};
    const DWORD shell = Owner(root);
    if (!shell) return {};

    // On recent Windows 11 builds Explorer composites layered children of
    // Progman. Only insert our own window between the icons and the backdrop.
    HWND icons = FindWindowExW(root, nullptr, L"SHELLDLL_DefView", nullptr);
    if (icons && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP)) {
        HWND background = FindWindowExW(root, icons, L"WorkerW", nullptr);
        if (Owner(background) == shell) return {root, icons};
        return {};
    }

    // Older Explorer puts the icons and wallpaper in consecutive top-level
    // WorkerWs. Other unrelated windows also use that class name.
    HWND worker = nullptr;
    bool foundIcons = false;
    while ((worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr))) {
        if (Owner(worker) != shell || !IsWindowVisible(worker)) continue;
        if (FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr)) {
            foundIcons = true;
        } else if (foundIcons) {
            return {worker, HWND_TOP};
        }
    }
    return {};
}

bool OwnChild(HWND window) {
    return window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId()
        && (GetWindowLongW(window, GWL_STYLE) & WS_CHILD);
}

bool Place(HWND window, HMONITOR monitor, Host host) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!host.parent || GetAncestor(window, GA_PARENT) != host.parent ||
        !GetMonitorInfoW(monitor, &info)) return false;

    // The virtual desktop may start at a negative X or Y. Zero displacement
    // is a successful mapping when the parent starts at the primary origin.
    RECT r = info.rcMonitor;
    SetLastError(ERROR_SUCCESS);
    if (!MapWindowPoints(nullptr, host.parent, reinterpret_cast<POINT*>(&r), 2)
        && GetLastError() != ERROR_SUCCESS) return false;
    return SetWindowPos(window, host.insertAfter, r.left, r.top,
                        r.right - r.left, r.bottom - r.top,
                        SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE;
}

} // namespace

HWND CreateWallpaperWindow(const wchar_t* className, HINSTANCE instance, HMONITOR monitor) {
    HWND root = Progman();
    if (!root) return nullptr;

    // Explorer's undocumented "raise desktop" request. Even when WorkerW
    // exists, the icon layer may still need to switch to transparent drawing.
    constexpr UINT raiseDesktop = 0x052C;
    constexpr UINT flags = SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT;
    if (!SendMessageTimeoutW(root, raiseDesktop, 0xD, 1, flags, 1000, nullptr))
        return nullptr;
    Host host = FindHost(root);
    if (!host.parent) {
        if (!SendMessageTimeoutW(root, raiseDesktop, 0, 0, flags, 1000, nullptr))
            return nullptr;
        host = FindHost(root);
        if (!host.parent) return nullptr;
    }

    DWORD ex = WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY | WS_EX_TRANSPARENT;
    if (host.insertAfter) ex |= WS_EX_LAYERED;
    HWND window = CreateWindowExW(ex, className, L"", WS_CHILD | WS_CLIPCHILDREN,
                                  0, 0, 0, 0, host.parent, nullptr, instance, nullptr);
    if (!window) return nullptr;
    if ((host.insertAfter && !SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA))
        || !Place(window, monitor, host)) {
        DestroyWindow(window);
        return nullptr;
    }
    return window;
}

bool PositionWallpaperWindow(HWND window, HMONITOR monitor) {
    return OwnChild(window) && Place(window, monitor, FindHost(Progman()));
}

bool WallpaperAttached(HWND window) {
    if (!OwnChild(window)) return false;
    Host host = FindHost(Progman());
    if (!host.parent || GetAncestor(window, GA_PARENT) != host.parent) return false;
    return !host.insertAfter ||
        (!FindWindowExW(host.parent, window, L"SHELLDLL_DefView", nullptr) &&
         FindWindowExW(host.parent, window, L"WorkerW", nullptr));
}

void DestroyWallpaperWindow(HWND window) {
    // The shell may have already destroyed our child. Never hide, reparent,
    // close or repaint another process's windows on exit.
    if (OwnChild(window)) DestroyWindow(window);
}
