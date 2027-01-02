#include "../src/source.h"

#include <windows.h>
#include <roapi.h>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {
struct Package {
    std::wstring dir;
    std::vector<std::wstring> files;

    bool Create() {
        wchar_t temp[MAX_PATH];
        const DWORD n = GetTempPathW(MAX_PATH, temp);
        if (!n || n >= MAX_PATH) return false;
        std::wstring path = temp + std::wstring(L"WispWall-test-") + std::to_wstring(GetCurrentProcessId())
                            + L"-" + std::to_wstring(GetTickCount64());
        if (!CreateDirectoryW(path.c_str(), nullptr)) return false;
        dir = path + L"\\";
        return true;
    }

    template<size_t N>
    bool Write(const wchar_t* name, const char (&bytes)[N]) {
        std::wstring path = dir + name;
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        files.push_back(path);
        DWORD written;
        bool ok = WriteFile(f, bytes, DWORD(N - 1), &written, nullptr) && written == N - 1;
        CloseHandle(f);
        return ok;
    }

    ~Package() {
        if (dir.empty()) return;
        for (const auto& file : files) DeleteFileW(file.c_str());
        RemoveDirectoryW(dir.c_str());
    }
};

bool Is(const std::wstring& path, Kind expected) {
    Source out;
    const auto error = ResolveSource(path.c_str(), out);
    if (expected == Kind::None) return error && !out.path[0] && out.kind == Kind::None;
    if (error || out.kind != expected) return false;
    return path[0] == L':' ? path == out.path : out.path[1] == L':';
}

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "source.cpp:%d failed: %s\n", __LINE__, #test); \
    return false; \
} } while (false)

bool Run() {
    CHECK(Is(L":pendulum", Kind::Pendulum));
    CHECK(Is(L":aurora", Kind::Scene));
    CHECK(Is(L":matrix", Kind::Scene));
    CHECK(Is(L":sunset", Kind::Scene));
    CHECK(Is(L":elements", Kind::Elements));
    CHECK(Is(L":turbulence", Kind::Scene));
    CHECK(Is(L":starlight", Kind::Scene));
    CHECK(Is(L":unknown", Kind::None));
    CHECK(Is(L"https://example.invalid/video.mp4", Kind::None));
    CHECK(Is(L"\\\\server\\share\\video.mp4", Kind::None));
    CHECK(Is(L"\\\\.\\NUL", Kind::None));
    CHECK(Is(std::wstring(1100, L'a'), Kind::None));
    Package p;
    CHECK(p.Create());
    CHECK(Is(p.dir, Kind::None));

    // Probe headers only. Decode tests exercise complete streams separately.
    CHECK(p.Write(L"cover.PNG", "\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"));
    CHECK(Is(p.dir + L"cover.PNG", Kind::Image));
    CHECK(p.Write(L"clip.mp4", "\x00\x00\x00\x18" "ftypisom"));
    CHECK(Is(p.dir + L"clip.mp4", Kind::Video));
    CHECK(p.Write(L"loop.webm", "\x1a\x45\xdf\xa3"));
    CHECK(Is(p.dir + L"loop.webm", Kind::Video));
    CHECK(p.Write(L"tiny.gif", "GIF89a\x01\x00\x01\x00\x00\x00\x00"));
    CHECK(Is(p.dir + L"tiny.gif", Kind::Animation));
    CHECK(p.Write(L"tiny.webp", "RIFF\x10\x00\x00\x00WEBPVP8X"));
    CHECK(Is(p.dir + L"tiny.webp", Kind::Animation));
    CHECK(p.Write(L"sky.hlsl", "float4 main() : SV_Target { return 0; }"));
    CHECK(Is(p.dir + L"sky.hlsl", Kind::Scene));
    CHECK(p.Write(L"truncated.wwp", "WWP1"));
    CHECK(Is(p.dir + L"truncated.wwp", Kind::None));
    CHECK(p.Write(L"wrong.wwp", "float4 main() : SV_Target { return 0; }"));
    CHECK(Is(p.dir + L"wrong.wwp", Kind::None));
    CHECK(p.Write(L"index.html", "<!DOCTYPE html><canvas></canvas>"));
    CHECK(Is(p.dir + L"index.html", Kind::Web));
    CHECK(Is(p.dir + L"index.html:hidden", Kind::None));
    CHECK(p.Write(L"wrong.mp4", "<html>not a video</html>"));
    CHECK(Is(p.dir + L"wrong.mp4", Kind::None));
    CHECK(p.Write(L"binary.html", "MZ<html>"));
    CHECK(Is(p.dir + L"binary.html", Kind::None));
    CHECK(p.Write(L"binary.mp4", "MZxxftypisom"));
    CHECK(Is(p.dir + L"binary.mp4", Kind::None));
    CHECK(p.Write(L"app.exe", "MZ"));
    CHECK(Is(p.dir + L"app.exe", Kind::None));

    const wchar_t* project = L"project.json";
    CHECK(p.Write(project, R"({"type":"Video","file":"clip.mp4"})"));
    CHECK(Is(p.dir, Kind::Video));
    CHECK(Is(p.dir + project, Kind::Video));
    const wchar_t* manifest = L"wispwall.json";
    CHECK(p.Write(manifest, "\xef\xbb\xbf" R"({"extra":{"file":"app.exe"},"type":"web","file":"./ind\u0065x.html"})"));
    Source result;
    CHECK(!ResolveSource(p.dir.c_str(), result));
    CHECK(result.kind == Kind::Web && result.path == p.dir + L"index.html");
    CHECK(Is(p.dir + project, Kind::Video));
    CHECK(p.Write(manifest, R"({"type":"web","file":"../index.html"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"web","file":"subdir/../index.html"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"web","file":"index.html:stream"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"web","file":"https://example.invalid/page.html"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"web","file":"index.html\u0000.exe"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"Video","file":"index.html"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"application","file":"app.exe"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"video","file":"app.exe"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"scene","file":"scene.pkg"})"));
    auto error = ResolveSource(p.dir.c_str(), result);
    CHECK(error && std::wcsstr(error, L"scene.pkg") && result.kind == Kind::None && !result.path[0]);
    CHECK(p.Write(manifest, R"({"type":"scene","file":"sky.hlsl"})"));
    CHECK(Is(p.dir, Kind::Scene));
    CHECK(p.Write(manifest, R"({"file":"index.html"})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, R"({"type":"web","file":42})"));
    CHECK(Is(p.dir, Kind::None));
    CHECK(p.Write(manifest, "{broken"));
    CHECK(Is(p.dir, Kind::None));
    return true;
}
} // namespace

int main() {
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    const bool ok = Run();
    RoUninitialize();
    if (ok) std::puts("Source checks passed");
    return ok ? 0 : 1;
}
