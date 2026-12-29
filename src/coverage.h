#pragma once

#include <windows.h>

// Call from a per-monitor DPI-aware thread. No polling or retained window handles.
bool IsMonitorCovered(HMONITOR monitor);

namespace coverage {

// Keep the remaining visible rectangles disjoint. If a split would overflow
// this small stack buffer, leave the larger visible rectangle intact.
class VisibleArea {
public:
    explicit VisibleArea(RECT work) { gaps_[0] = work; }
    bool Subtract(RECT frame);
    bool Empty() const { return count_ == 0; }

private:
    static constexpr int Capacity = 64;
    RECT gaps_[Capacity];
    int count_ = 1;
};

inline bool Candidate(DWORD style, DWORD extended) {
    return (style & (WS_VISIBLE | WS_MINIMIZE | WS_CHILD)) == WS_VISIBLE &&
           !(extended & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW));
}

inline bool OpaqueLayer(DWORD flags, BYTE alpha) {
    return flags == LWA_ALPHA && alpha == 255;
}

} // namespace coverage
