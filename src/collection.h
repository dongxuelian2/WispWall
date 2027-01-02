#pragma once
#include <windows.h>

void ShowCollection(HWND owner, RECT bounds);
void LayoutCollection(RECT bounds);
void HideCollection();
void CloseCollection();
bool CollectionDownloading();
