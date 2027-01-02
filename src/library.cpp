#include "library.h"

#include <windows.h>
#include <shlobj.h>
#include <strsafe.h>
#include <cstring>
#include <cwchar>
#include <memory>
#include <new>

namespace {
struct Preset { Kind kind; const wchar_t* name; };
constexpr Preset presets[] = {
    {Kind::Pendulum, L":pendulum"}, {Kind::Scene, L":turbulence"},
    {Kind::Elements, L":elements"}, {Kind::Scene, L":starlight"},
    {Kind::Scene, L":aurora"}, {Kind::Scene, L":matrix"}, {Kind::Scene, L":sunset"}
};

bool Same(const wchar_t* a, const wchar_t* b) {
    return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

bool Device(const wchar_t* start, const wchar_t* end) {
    const wchar_t* ext = start;
    while (ext < end && *ext != L'.') ++ext;
    while (ext > start && ext[-1] == L' ') --ext;
    const int len = int(ext - start);
    if (len < 3 || len > 4) return false;
    auto is = [&](const wchar_t* text) {
        return CompareStringOrdinal(start, 3, text, 3, TRUE) == CSTR_EQUAL;
    };
    if (len == 3) return is(L"NUL") || is(L"CON") || is(L"PRN") || is(L"AUX");
    return (is(L"COM") || is(L"LPT")) && std::wcschr(L"0123456789¹²³", start[3]);
}

// Only accept names that ResolveSource could have stored. Never open, probe or
// resolve a saved asset here. A disconnected drive may come back later.
bool Valid(Kind kind, const wchar_t* path) {
    if (path[0] == L':') {
        for (auto preset : presets) if (Same(path, preset.name)) return kind == preset.kind;
        return false;
    }
    const wchar_t drive = path[0];
    if (!((drive >= L'A' && drive <= L'Z') || (drive >= L'a' && drive <= L'z')) ||
        path[1] != L':' || path[2] != L'\\' || std::wcspbrk(path + 2, L":*?\"<>|/")) return false;
    const wchar_t root[]{drive, L':', L'\\', 0};
    if (GetDriveTypeW(root) == DRIVE_REMOTE) return false;
    const wchar_t* part = path + 3;
    for (const wchar_t* p = part;; ++p) {
        if (*p && *p != L'\\') {
            if (*p < 32) return false;
            continue;
        }
        if (part == p || p[-1] == L'.' || p[-1] == L' ' || Device(part, p)) return false;
        if (!*p) break;
        part = p + 1;
    }
    const wchar_t* ext = std::wcsrchr(part,L'.');
    if (!ext) return false;
    switch (kind) {
    case Kind::Image:
        return Same(ext,L".png") || Same(ext,L".bmp") || Same(ext,L".jpg") || Same(ext,L".jpeg");
    case Kind::Video:
        return Same(ext,L".mp4") || Same(ext,L".m4v") || Same(ext,L".mov") || Same(ext,L".webm") ||
               Same(ext,L".mkv") || Same(ext,L".avi") || Same(ext,L".wmv");
    case Kind::Animation: return Same(ext,L".gif") || Same(ext,L".webp");
    case Kind::Web: return Same(ext,L".htm") || Same(ext,L".html");
    case Kind::Scene: return Same(ext,L".hlsl") || Same(ext,L".wwp");
    default: return false;
    }
}

constexpr size_t pathCapacity = sizeof(Source::path) / sizeof(wchar_t);
constexpr size_t configCapacity = 2048;
using ConfigPath = wchar_t[configCapacity];

bool Location(ConfigPath& path, const wchar_t* overridePath, bool create, bool legacy = false) {
    if (overridePath) {
        if (!*overridePath) return false;
        const DWORD n = GetFullPathNameW(overridePath, DWORD(configCapacity), path, nullptr);
        return n && n < configCapacity && path[1] == L':' && path[2] == L'\\';
    }
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path)) ||
        FAILED(StringCchCatW(path, configCapacity, L"\\WispWall"))) return false;
    if (create && !CreateDirectoryW(path, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    return SUCCEEDED(StringCchCatW(path, configCapacity, legacy ? L"\\library.v1" : L"\\library.v2"));
}

// UTF-16LE code units: "WL2", count, sort, [kind, NUL-terminated path]...,
// then a 32-bit checksum for accidental corruption. No struct padding on disk.
// Keep WL1 untouched for older builds that cannot validate external scenes.
constexpr size_t header = 5, trailer = 2;
constexpr size_t maxWords = header + Library::limit * (1 + pathCapacity) + trailer;
DWORD Checksum(const wchar_t* data, size_t n) {
    DWORD value = 2166136261u;
    for (size_t i = 0; i < n; ++i) value = (value ^ data[i]) * 16777619u;
    return value;
}

bool Replace(const wchar_t* path, const wchar_t* data, DWORD bytes) {
    ConfigPath temp;
    if (FAILED(StringCchPrintfW(temp, configCapacity, L"%ls.%lu.%lu.%llu.tmp", path,
           GetCurrentProcessId(), GetCurrentThreadId(), GetTickCount64()))) return false;
    HANDLE file = CreateFileW(temp, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, data, bytes, &written, nullptr) && written == bytes && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp);
    return false;
}
} // namespace

int Library::Find(const wchar_t* path) const {
    if (path && *path)
        for (int i = 0; i < count; ++i) if (Same(items[i].path, path)) return i;
    return -1;
}

int Library::Add(const Source& src) {
    if (!std::wmemchr(src.path, 0, pathCapacity) || !Valid(src.kind, src.path)) return -1;
    const int i = Find(src.path);
    if (i >= 0) return i;
    if (count >= limit) return -1;
    if (removedAt >= 0 && Same(removed.path, src.path)) removedAt = -1;
    items[count] = src;
    return count++;
}

bool Library::Move(int from, int to) {
    if (from < 0 || from >= count || to < 0 || to >= count) return false;
    if (from == to) return true;
    const Source saved = items[from];
    if (from < to)
        std::memmove(items + from, items + from + 1, (to - from) * sizeof(Source));
    else
        std::memmove(items + to + 1, items + to, (from - to) * sizeof(Source));
    items[to] = saved;
    return true;
}

bool Library::Remove(int i) {
    if (i < 0 || i >= count) return false;
    removed = items[i];
    removedAt = i;
    --count;
    if (i < count) std::memmove(items + i, items + i + 1, (count - i) * sizeof(Source));
    items[count] = {};
    return true;
}

bool Library::CanUndo() const { return removedAt >= 0 && count < limit; }

int Library::Undo() {
    if (!CanUndo()) return -1;
    const int position = removedAt;
    if (position < count)
        std::memmove(items + position + 1, items + position, (count - position) * sizeof(Source));
    items[position] = removed;
    ++count;
    removedAt = -1;
    return position;
}

int Library::Restore() {
    const int before = count;
    for (auto preset : presets) {
        Source src{preset.kind};
        StringCchCopyW(src.path, pathCapacity, preset.name);
        Add(src);
    }
    return count - before;
}

bool Library::Load(const wchar_t* overridePath) {
    ConfigPath path;
    if (!Location(path, overridePath, false)) return false;
    auto open = [&] {
        return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    };
    HANDLE file = open();
    // Never overwrite the old catalogue, so a rollback can still use it.
    if (file == INVALID_HANDLE_VALUE && !overridePath && GetLastError() == ERROR_FILE_NOT_FOUND) {
        if (!Location(path, nullptr, false, true)) return false;
        file = open();
    }
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return false;
        count = sort = 0;
        removedAt = -1;
        Restore();
        return true;
    }
    LARGE_INTEGER size{};
    std::unique_ptr<wchar_t[]> data;
    DWORD bytes = 0;
    if (GetFileType(file) == FILE_TYPE_DISK && GetFileSizeEx(file, &size) &&
        size.QuadPart >= LONGLONG((header + trailer) * 2) && size.QuadPart <= LONGLONG(maxWords * 2) &&
        !(size.LowPart & 1)) {
        data.reset(new (std::nothrow) wchar_t[size.LowPart / 2]);
    }
    const bool ok = data && ReadFile(file, data.get(), size.LowPart, &bytes, nullptr) && bytes == size.LowPart;
    CloseHandle(file);
    if (!ok || data[3] > limit || data[4] > 2) return false;
    const bool legacy = !std::wmemcmp(data.get(), L"WL1", 3);
    if (!legacy && std::wmemcmp(data.get(), L"WL2", 3)) return false;
    const size_t end = bytes / 2 - trailer;
    if (Checksum(data.get(), end) != (DWORD(data[end]) | (DWORD(data[end + 1]) << 16))) return false;

    // Validate the entire file before changing the live library or undo slot.
    const wchar_t* paths[limit];
    size_t offset = header;
    for (int i = 0; i < data[3]; ++i) {
        if (offset >= end) return false;
        const Kind kind = Kind(data[offset++]);
        paths[i] = data.get() + offset;
        const auto nul = std::wmemchr(paths[i], 0, end - offset);
        if (!nul || size_t(nul - paths[i]) >= pathCapacity) return false;
        // A development build stored extra built-ins in WL2. Skip retired
        // selectors without dropping the user's other entries or their order.
        if (!Valid(kind,paths[i]) && (legacy || kind!=Kind::Scene || *paths[i]!=L':')) return false;
        for (int j = 0; j < i; ++j) if (Same(paths[i], paths[j])) return false;
        offset = size_t(nul - data.get()) + 1;
    }
    if (offset != end) return false;
    count = 0;
    sort = data[4];
    removedAt = -1;
    for (int i = 0; i < data[3]; ++i) {
        const auto kind = Kind(paths[i][-1]);
        if (*paths[i]==L':' && !Valid(kind,paths[i])) continue;
        items[count].kind = kind;
        StringCchCopyW(items[count++].path, pathCapacity, paths[i]);
    }
    return true;
}

bool Library::Save(const wchar_t* overridePath) const {
    if (count < 0 || count > limit || sort < 0 || sort > 2) return false;
    size_t words = header + trailer;
    for (int i = 0; i < count; ++i) {
        const auto path = items[i].path;
        const auto nul = std::wmemchr(path, 0, pathCapacity);
        if (!nul || !Valid(items[i].kind, path) || Find(path) != i) return false;
        words += 2 + size_t(nul - path);
    }
    std::unique_ptr<wchar_t[]> data(new (std::nothrow) wchar_t[words]);
    if (!data) return false;
    std::wmemcpy(data.get(), L"WL2", 3);
    data[3] = wchar_t(count);
    data[4] = wchar_t(sort);
    size_t offset = header;
    for (int i = 0; i < count; ++i) {
        data[offset++] = wchar_t(items[i].kind);
        const size_t n = std::wcslen(items[i].path) + 1;
        std::wmemcpy(data.get() + offset, items[i].path, n);
        offset += n;
    }
    const DWORD checksum = Checksum(data.get(), offset);
    data[offset] = wchar_t(checksum & 0xffff);
    data[offset + 1] = wchar_t(checksum >> 16);
    ConfigPath path;
    return Location(path, overridePath, true) && Replace(path, data.get(), DWORD(words * 2));
}
