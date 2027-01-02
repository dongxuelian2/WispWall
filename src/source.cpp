#include "source.h"
#include "point_scene.h"

#include <windows.h>
#include <roapi.h>
#ifdef __MINGW32__
// MinGW aliases boolean to BYTE and defines the same IReference specialization
// twice. JSON uses neither boxed type, so omit the duplicate declaration.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <strsafe.h>
#include <cstring>
#include <cwchar>
#include <memory>
#include <new>

namespace {
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
using namespace ABI::Windows::Data::Json;

constexpr wchar_t BadPath[] = L"请选择本机磁盘上的普通文件或壁纸目录。不能使用网络路径、设备、数据流或重解析点。";
constexpr wchar_t BadPackage[] = L"清单的 file 必须是包内相对路径，不能使用上级目录、链接、网址或数据流。";
constexpr wchar_t BadScene[] = L"此专有场景需要原始运行时。WispWall 不支持 scene.pkg 包、专有材质或场景脚本，可改用视频、网页或 HLSL。";
constexpr wchar_t BadType[] = L"不支持该文件类型。WispWall 不会启动壁纸包中的程序或命令。";
constexpr wchar_t BadHeader[] = L"文件头与扩展名不符，或文件已损坏。";

bool Same(const wchar_t* a, const wchar_t* b) {
    return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

bool Slash(wchar_t ch) { return ch == L'\\' || ch == L'/'; }

const wchar_t* Name(const wchar_t* path) {
    const auto slash = std::wcsrchr(path, L'\\');
    return slash ? slash + 1 : path;
}

// Check each component before descending, so a junction inside a package
// cannot redirect an asset lookup outside the package or onto a network.
DWORD LocalAttributes(wchar_t* path) {
    if (!path[0] || path[1] != L':' || path[2] != L'\\' || std::wcspbrk(path + 2, L":*?\"<>|"))
        return INVALID_FILE_ATTRIBUTES;
    const wchar_t root[]{path[0], L':', L'\\', 0};
    const UINT drive = GetDriveTypeW(root);
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK && drive != DRIVE_CDROM)
        return INVALID_FILE_ATTRIBUTES;
    for (wchar_t* p = path + 3;; ++p) {
        if (*p && *p != L'\\') continue;
        const wchar_t saved = *p;
        *p = 0;
        const DWORD attr = GetFileAttributesW(path);
        *p = saved;
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)))
            return INVALID_FILE_ATTRIBUTES;
        if (!saved) return attr;
    }
}

struct InputFile {
    HANDLE handle;
    explicit InputFile(const wchar_t* path)
        : handle(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {}
    ~InputFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }

    bool Read(void* data, DWORD capacity, DWORD& bytes) const {
        return handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_DISK &&
               ReadFile(handle, data, capacity, &bytes, nullptr) && bytes;
    }
};

// These checks identify the container. The selected native decoder still
// validates the stream, codec and dimensions when opening it.
Kind Identify(const wchar_t* ext, const BYTE* data, DWORD n) {
    auto at = [&](DWORD pos, const char* marker, DWORD size) {
        return n >= pos + size && !std::memcmp(data + pos, marker, size);
    };
    if (at(0, "MZ", 2)) return Kind::None;
    if (Same(ext, L".png") && at(0, "\x89PNG\r\n\x1a\n", 8) && at(12, "IHDR", 4)) return Kind::Image;
    if ((Same(ext, L".jpg") || Same(ext, L".jpeg")) && at(0, "\xff\xd8\xff", 3)) return Kind::Image;
    if (Same(ext, L".bmp") && n >= 26 && at(0, "BM", 2)) return Kind::Image;
    if (Same(ext, L".gif") && n >= 13 && (at(0, "GIF89a", 6) || at(0, "GIF87a", 6)))
        return Kind::Animation;
    if (Same(ext, L".webp") && at(0, "RIFF", 4) && at(8, "WEBPVP8", 7) && n >= 16 &&
        (data[15] == 'X' || data[15] == 'L' || data[15] == ' ')) return Kind::Animation;
    if ((Same(ext, L".mp4") || Same(ext, L".m4v") || Same(ext, L".mov")) && n >= 12 &&
        (at(4, "ftyp", 4) || at(4, "moov", 4) || at(4, "mdat", 4) ||
         at(4, "wide", 4) || at(4, "free", 4))) return Kind::Video;
    if ((Same(ext, L".webm") || Same(ext, L".mkv")) && at(0, "\x1a\x45\xdf\xa3", 4)) return Kind::Video;
    if (Same(ext, L".avi") && at(0, "RIFF", 4) && at(8, "AVI ", 4)) return Kind::Video;
    if (Same(ext, L".wmv") && at(0, "\x30\x26\xb2\x75\x8e\x66\xcf\x11", 8)) return Kind::Video;
    for (DWORD i = 0; i < n; ++i)
        if (data[i] < 0x20 && data[i] != '\r' && data[i] != '\n' && data[i] != '\t' && data[i] != '\f')
            return Kind::None;
    if ((Same(ext, L".html") || Same(ext, L".htm")) && std::memchr(data, '<', n)) return Kind::Web;
    if (Same(ext, L".hlsl")) return Kind::Scene;
    return Kind::None;
}

const wchar_t* Asset(Source& source, Kind expected = Kind::None) {
    const auto name = Name(source.path);
    const auto ext = std::wcsrchr(name, L'.');
    if (!ext) return BadType;
    if (Same(ext, L".pkg") || Same(name, L"scene.json")) return BadScene;
    if (Same(ext, L".exe") || Same(ext, L".dll") || Same(ext, L".bat") || Same(ext, L".cmd") ||
        Same(ext, L".lnk") || Same(ext, L".ps1") || Same(ext, L".msi")) return BadType;
    InputFile file(source.path);
    Kind kind;
    if (point_scene::Is(name)) {
        LARGE_INTEGER size{};
        if (file.handle == INVALID_HANDLE_VALUE || GetFileType(file.handle)!=FILE_TYPE_DISK ||
            !GetFileSizeEx(file.handle,&size) || !point_scene::Validate(file.handle,size.QuadPart)) return BadHeader;
        kind = Kind::Scene;
    } else {
        BYTE data[4096];
        DWORD n = 0;
        if (!file.Read(data,sizeof(data),n)) return L"无法读取壁纸文件，或文件为空。";
        kind = Identify(ext,data,n);
    }
    if (kind == Kind::None) return BadHeader;
    if (expected != Kind::None && expected != kind) return L"清单中的 type 与实际壁纸资源不符。";
    source.kind = kind;
    return nullptr;
}

bool ReadManifest(const wchar_t* path, HString& type, HString& file) {
    InputFile input(path);
    LARGE_INTEGER length;
    if (input.handle == INVALID_HANDLE_VALUE || !GetFileSizeEx(input.handle, &length) ||
        length.QuadPart <= 0 || length.QuadPart > 1024 * 1024) return false;
    const DWORD size = length.LowPart;
    std::unique_ptr<char[]> bytes(new (std::nothrow) char[size]);
    std::unique_ptr<wchar_t[]> json(new (std::nothrow) wchar_t[size + 1]);
    DWORD count;
    if (!bytes || !json || !input.Read(bytes.get(), size, count) || count != size ||
        std::memchr(bytes.get(), 0, size)) return false;
    const int bom = size >= 3 && !std::memcmp(bytes.get(), "\xef\xbb\xbf", 3) ? 3 : 0;
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.get() + bom, int(size) - bom,
                                      json.get(), int(size));
    if (!n) return false;
    json[n] = 0;
    ComPtr<IJsonValueStatics> parser;
    ComPtr<IJsonValue> root;
    ComPtr<IJsonObject> object;
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Json_JsonValue).Get(),
                                      IID_PPV_ARGS(parser.GetAddressOf()))) ||
        FAILED(parser->Parse(HStringReference(json.get(), n).Get(), &root)) ||
        FAILED(root->GetObject(&object)) ||
        FAILED(object->GetNamedString(HStringReference(L"type").Get(), type.GetAddressOf())) ||
        FAILED(object->GetNamedString(HStringReference(L"file").Get(), file.GetAddressOf()))) return false;
    return type.Length() && type.Length() == std::wcslen(type.GetRawBuffer(nullptr)) &&
           file.Length() && file.Length() == std::wcslen(file.GetRawBuffer(nullptr));
}

Kind DeclaredKind(const wchar_t* type) {
    if (Same(type, L"image") || Same(type, L"static")) return Kind::Image;
    if (Same(type, L"video")) return Kind::Video;
    if (Same(type, L"animation") || Same(type, L"gif") || Same(type, L"webp")) return Kind::Animation;
    if (Same(type, L"web") || Same(type, L"html")) return Kind::Web;
    if (Same(type, L"scene") || Same(type, L"shader")) return Kind::Scene;
    return Kind::None;
}

bool SafeRelative(const wchar_t* file) {
    if (!*file || Slash(*file) || std::wcspbrk(file, L":*?\"<>|")) return false;
    const wchar_t* start = file;
    for (const wchar_t* p = file;; ++p) {
        if (*p && !Slash(*p)) {
            if (*p < 32) return false;
            continue;
        }
        if (p == start || p[-1] == L' ' || (p[-1] == L'.' && p - start != 1)) return false;
        if (!*p) return true;
        start = p + 1;
    }
}

const wchar_t* Package(Source& source) {
    HString type, file;
    if (!ReadManifest(source.path, type, file))
        return L"清单须为不超过 1 MiB 的 UTF-8 JSON 对象，包含非空字符串 type 和 file。";
    const Kind expected = DeclaredKind(type.GetRawBuffer(nullptr));
    if (expected == Kind::None) return BadType;
    const wchar_t* asset = file.GetRawBuffer(nullptr);
    if (!SafeRelative(asset)) return BadPackage;
    if (expected == Kind::Scene) {
        const wchar_t* ext = std::wcsrchr(asset, L'.');
        if (!ext || (!Same(ext, L".hlsl") && !point_scene::Is(asset))) return BadScene;
    }
    wchar_t joined[ARRAYSIZE(source.path)];
    const size_t base = Name(source.path) - source.path;
    if (FAILED(StringCchCopyNW(joined, ARRAYSIZE(joined), source.path, base)) ||
        FAILED(StringCchCatW(joined, ARRAYSIZE(joined), asset))) return BadPackage;
    const DWORD n = GetFullPathNameW(joined, ARRAYSIZE(source.path), source.path, nullptr);
    if (!n || n >= ARRAYSIZE(source.path) || std::wcsncmp(source.path, joined, base)) return BadPackage;
    const DWORD attr = LocalAttributes(source.path);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
        return L"清单指定的资源缺失，或不是包内的本地普通文件。";
    return Asset(source, expected);
}

const wchar_t* Resolve(const wchar_t* input, Source& source) {
    if (!input || !*input) return L"请选择壁纸文件或壁纸目录。";
    if (Same(input, L":pendulum") || Same(input, L":aurora") || Same(input,L":elements") ||
        Same(input,L":matrix") || Same(input,L":sunset") ||
        Same(input, L":turbulence") || Same(input, L":starlight")) {
        source.kind = Same(input,L":elements") ? Kind::Elements :
                      Same(input, L":pendulum") ? Kind::Pendulum : Kind::Scene;
        StringCchCopyW(source.path, ARRAYSIZE(source.path), input);
        return nullptr;
    }
    if (Slash(input[0]) && Slash(input[1])) return BadPath;
    const DWORD n = GetFullPathNameW(input, ARRAYSIZE(source.path), source.path, nullptr);
    if (!n || n >= ARRAYSIZE(source.path)) return BadPath;
    DWORD attr = LocalAttributes(source.path);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return L"文件不存在或无法访问。请选择本机普通文件，不能使用网络路径、设备、数据流或重解析点。";
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        size_t end = n;
        if (source.path[end - 1] != L'\\') {
            if (FAILED(StringCchCatW(source.path, ARRAYSIZE(source.path), L"\\"))) return BadPath;
            ++end;
        }
        if (FAILED(StringCchCatW(source.path, ARRAYSIZE(source.path), L"wispwall.json"))) return BadPath;
        if (GetFileAttributesW(source.path) == INVALID_FILE_ATTRIBUTES) {
            source.path[end] = 0;
            if (FAILED(StringCchCatW(source.path, ARRAYSIZE(source.path), L"project.json"))) return BadPath;
        }
        attr = LocalAttributes(source.path);
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
            return L"目录中没有可读的 wispwall.json 或 project.json。";
    }
    const auto name = Name(source.path);
    if (Same(name, L"wispwall.json") || Same(name, L"project.json")) return Package(source);
    return Asset(source);
}
} // namespace

bool IsPointScene(const Source& source) {
    return source.kind == Kind::Scene && point_scene::Is(source.path);
}

const wchar_t* ResolveSource(const wchar_t* input, Source& out) {
    Source result;
    const auto error = Resolve(input, result);
    out = error ? Source{} : result;
    return error;
}
