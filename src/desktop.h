#pragma once

#include <windows.h>

// Call on the UI thread with per-monitor DPI awareness. Register a class
// without CS_OWNDC/CS_CLASSDC and show the child with SW_SHOWNOACTIVATE.
HWND CreateWallpaperWindow(const wchar_t* className, HINSTANCE instance, HMONITOR monitor);
bool PositionWallpaperWindow(HWND window, HMONITOR monitor);
bool WallpaperAttached(HWND window);
void DestroyWallpaperWindow(HWND window);
