#pragma once
#include <windows.h>
#include <memory>

namespace collection {
constexpr int MaxItems = 128;
struct Item {
    wchar_t id[64]{}, title[81]{}, description[241]{}, extension[8]{};
    wchar_t sha256[65]{}, coverSha256[65]{};
    DWORD size = 0, version = 0;
};
struct Catalog {
    int count = 0;
    Item items[MaxItems]{};
};
struct Cover {
    std::unique_ptr<BYTE[]> bytes;
    DWORD size = 0;
};

// Run on a WinRT-initialized worker. No UI callbacks. Errors are static
// strings, nullptr means success. Even Installed verifies the complete file.
const wchar_t* FetchCatalog(Catalog&, volatile LONG* cancel = nullptr);
const wchar_t* FetchCover(const Item&, Cover&, volatile LONG* cancel = nullptr);
const wchar_t* Download(const Item&, wchar_t (&path)[1024], const Cover* cover = nullptr,
                        volatile LONG* cancel = nullptr, volatile LONG* received = nullptr);
bool Installed(const Item&, wchar_t (&path)[1024], volatile LONG* cancel = nullptr);
}
