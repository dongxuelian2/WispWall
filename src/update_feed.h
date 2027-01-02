#pragma once
#include <windows.h>

namespace update {
struct Release {
    wchar_t version[40];
    DWORD size; // Only the API provides a size. The checksum file supplies the digest alone.
    BYTE sha256[32];
};
bool Newer(const wchar_t* candidate,const wchar_t* installed);
bool Latest(Release& release);
bool Download(const Release& release,HANDLE output);
}
