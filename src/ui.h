#pragma once
#include "renderer.h"
#include "source.h"

void ShowSettings(HWND owner);
void ShowOnline(HWND owner, RECT bounds);
void HideOnline();
void CloseOnline();
bool OnlineDownloading();
bool SpaceDownloading();
void LayoutOnline(RECT bounds);
HWND OnlineWindow();
void OpenSpace();
void RememberSpace(const wchar_t* media);
void VisitSpace(const wchar_t* slug);
void SearchOnline(const wchar_t* query);
void ShowSpace(HWND owner,RECT bounds);
void LayoutSpace(RECT bounds);
void CloseSpace();
void LeaveSpace(const wchar_t* query=nullptr);
void ReturnToLibrary();
void SwitchTab(int index);
bool ImportOnline(const wchar_t* file);
bool ImportCollection(const wchar_t* file,bool apply);
bool FilterSettings(MSG* message);
void CloseSettings();
bool SettingsOpen();
bool StartsAtLogin();
bool StartAtLogin(bool enabled);
bool DailyEnabled();
unsigned DailyMonitor();
bool SetDaily(bool enabled,unsigned monitor);
bool ShuffleNow(unsigned monitor);
bool CanUndoShuffle(unsigned monitor);
bool UndoShuffle(unsigned monitor);
bool PauseOnBattery();
bool SetBatteryPause(bool enabled);
bool BatteryBlocked();
bool IsDownloaded(const Source& src);
bool CancelSource(unsigned monitor,const Source& expected);
void SetGlobalPause(bool enabled);
bool PlaybackPaused();
void PausePlayback(bool pause);
void SyncPlayback();
void SyncSettings();
void SyncUpdates();
void StopUsing(const wchar_t* path);
HICON AppIcon(); // shared, owned by the module

// Host callbacks. Monitor 0 means all, 1 is primary.
bool ApplySource(unsigned monitor, const wchar_t* input, const Options& options, bool globalPause);
bool ReadOptions(unsigned monitor, Source& source, Options& options, bool& globalPause);
void SettingsClosed();
