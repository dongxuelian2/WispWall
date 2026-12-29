#include "coverage.h"

#include <dwmapi.h>

bool coverage::VisibleArea::Subtract(RECT frame) {
    // Visit the original gaps backwards so a tail swap cannot skip one.
    for (int i = count_ - 1; i >= 0; --i) {
        const RECT gap = gaps_[i];
        RECT cut;
        if (!IntersectRect(&cut, &gap, &frame)) continue;

        RECT parts[4];
        int n = 0;
        if (gap.top < cut.top)       parts[n++] = {gap.left, gap.top, gap.right, cut.top};
        if (cut.bottom < gap.bottom) parts[n++] = {gap.left, cut.bottom, gap.right, gap.bottom};
        if (gap.left < cut.left)     parts[n++] = {gap.left, cut.top, cut.left, cut.bottom};
        if (cut.right < gap.right)   parts[n++] = {cut.right, cut.top, gap.right, cut.bottom};
        if (count_ - 1 + n > Capacity) continue;
        gaps_[i] = gaps_[--count_];
        for (int j = 0; j < n; ++j) gaps_[count_++] = parts[j];
    }
    return Empty();
}

namespace {
struct Scan {
    HWND shell;
    RECT work;
    coverage::VisibleArea visible;
};

BOOL CALLBACK VisitWindow(HWND window, LPARAM param) {
    Scan& scan = *reinterpret_cast<Scan*>(param);
    // Stop at the desktop, including when "Show desktop" has raised it above
    // other windows. The icon view can be in Progman or a top-level WorkerW.
    if (window == scan.shell) return FALSE;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if (!(style & WS_VISIBLE)) return TRUE;
    wchar_t name[32];
    if (!GetClassNameW(window, name, ARRAYSIZE(name))) return TRUE;
    if (lstrcmpW(name, L"WorkerW") == 0 || lstrcmpW(name, L"Progman") == 0)
        return !FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr);
    if (lstrcmpW(name, L"Shell_TrayWnd") == 0 || lstrcmpW(name, L"Shell_SecondaryTrayWnd") == 0)
        return TRUE;

    const DWORD extended = GetWindowLongW(window, GWL_EXSTYLE);
    if (!coverage::Candidate(style, extended)) return TRUE;
    if (extended & WS_EX_LAYERED) {
        BYTE alpha = 0;
        DWORD flags = 0;
        if (!GetLayeredWindowAttributes(window, nullptr, &alpha, &flags) ||
            !coverage::OpaqueLayer(flags, alpha)) return TRUE;
    }

    RECT bounds, overlap;
    if (!GetWindowRect(window, &bounds) || !IntersectRect(&overlap, &scan.work, &bounds))
        return TRUE;
    DWORD cloaked = 0;
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
        return TRUE;

    // DWM excludes invisible resize borders. A custom window region can
    // further limit the opaque rectangle, or contain holes we cannot count.
    RECT frame;
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
        return TRUE;
    RECT region;
    switch (GetWindowRgnBox(window, &region)) {
    case NULLREGION:
    case COMPLEXREGION:
        return TRUE;
    case SIMPLEREGION:
        OffsetRect(&region, bounds.left, bounds.top);
        if (!IntersectRect(&frame, &frame, &region)) return TRUE;
        break;
    }
    return !scan.visible.Subtract(frame);
}
} // namespace

bool IsMonitorCovered(HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info) || IsRectEmpty(&info.rcWork)) return false;
    Scan scan{GetShellWindow(), info.rcWork, coverage::VisibleArea(info.rcWork)};
    EnumWindows(VisitWindow, reinterpret_cast<LPARAM>(&scan));
    return scan.visible.Empty();
}
