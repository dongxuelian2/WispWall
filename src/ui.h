#pragma once
#include "renderer.h"
#include "source.h"

void ShowSettings(HWND owner);
bool FilterSettings(MSG* message);
void CloseSettings();
HICON AppIcon(); // shared, owned by the module

// Host callbacks. Monitor 0 means all, 1 is primary.
bool ApplySource(unsigned monitor, const wchar_t* input, const Options& options, bool globalPause);
bool ReadOptions(unsigned monitor, Source& source, Options& options, bool& globalPause);
void SettingsClosed();
