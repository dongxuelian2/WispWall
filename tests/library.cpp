#include "../src/library.h"

#include <windows.h>
#include <strsafe.h>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <new>

namespace {
#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "library.cpp:%d failed: %s\n", __LINE__, #test); \
    return false; \
} } while (false)

struct Fixture {
    wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{};
    bool created = false;

    bool Create() {
        wchar_t root[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, root);
        if (!n || n >= MAX_PATH ||
            FAILED(StringCchPrintfW(dir, MAX_PATH, L"%lsWispWall-Lib-%lu-%llu", root,
                                    GetCurrentProcessId(), GetTickCount64()))) return false;
        if (!CreateDirectoryW(dir, nullptr)) return false;
        created = true;
        return SUCCEEDED(StringCchPrintfW(path, MAX_PATH, L"%ls\\library.v1", dir));
    }

    ~Fixture() {
        if (created) {
            DeleteFileW(path);
            RemoveDirectoryW(dir);
        }
    }
};

bool Run() {
    Fixture f;
    CHECK(f.Create());
    std::unique_ptr<Library> writer(new (std::nothrow) Library);
    std::unique_ptr<Library> reader(new (std::nothrow) Library);
    CHECK(writer && reader);
    Library& a = *writer;
    Library& b = *reader;
    CHECK(a.Load(f.path) && a.count == 7 && a.sort == 0 && !a.CanUndo());
    // A WL1 list must preserve the user's ordering and hidden defaults. A
    // removed built-in from a development WL2 list must not wipe the rest.
    for(bool legacy : {true,false}) {
        wchar_t data[96]={L'W',L'L',legacy?L'1':L'2',wchar_t(legacy?2:3),2};
        size_t n=5;
        auto add=[&](const wchar_t* value) {
            data[n++]=wchar_t(Kind::Scene);
            size_t length=wcslen(value)+1;
            std::wmemcpy(data+n,value,length);
            n+=length;
        };
        add(L":sunset");
        if(!legacy) add(L":retired");
        add(L":matrix");
        DWORD sum=2166136261u;
        for(size_t i=0;i<n;++i) sum=(sum^data[i])*16777619u;
        data[n++]=wchar_t(sum);
        data[n++]=wchar_t(sum>>16);
        HANDLE file=CreateFileW(f.path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
        CHECK(file!=INVALID_HANDLE_VALUE);
        DWORD written;
        bool ok=WriteFile(file,data,DWORD(n*2),&written,nullptr) && written==n*2;
        CloseHandle(file);
        CHECK(ok && b.Load(f.path) && b.count==2 && b.sort==2);
        CHECK(b.Find(L":sunset")==0 && b.Find(L":matrix")==1 && b.Find(L":aurora")==-1);
    }
    const wchar_t* initial[] = {L":pendulum", L":turbulence", L":elements",
                                L":starlight", L":aurora", L":matrix", L":sunset"};
    for (int i = 0; i < 7; ++i) CHECK(a.Find(initial[i]) == i);
    CHECK(a.items[0].kind == Kind::Pendulum && a.items[2].kind == Kind::Elements);
    CHECK(a.Restore() == 0 && a.Find(nullptr) == -1 && a.Find(L":unknown") == -1);
    CHECK(a.Add({Kind::Scene, L":AURORA"}) == 4 && a.count == 7);
    CHECK(a.Add({Kind::Scene, L":pendulum"}) == -1);
    CHECK(a.Add({Kind::Elements, L":unknown"}) == -1);
    CHECK(a.Add({Kind::None, L"C:\\video.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"relative.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"\\\\server\\share\\clip.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"\\\\?\\C:\\clip.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"C:\\..\\clip.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"C:\\CON.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"C:\\sample.mp4:stream.mp4"}) == -1);
    CHECK(a.Add({Kind::Video, L"C:\\sample.exe"}) == -1);
    CHECK(a.Add({Kind::Image, L"C:\\sample.mp4"}) == -1);
    Source oversized{Kind::Video};
    std::wmemset(oversized.path, L'x', ARRAYSIZE(oversized.path));
    CHECK(a.Add(oversized) == -1);
    CHECK(a.count == 7 && !a.Move(-1, 0) && !a.Move(0, 7) && !a.Remove(7));
    CHECK(a.Move(0, 6) && a.Find(initial[0]) == 6 && a.Find(initial[1]) == 0);
    CHECK(a.Move(6, 2) && a.Find(initial[0]) == 2 && a.Find(initial[2]) == 1);
    CHECK(a.Remove(1) && a.CanUndo() && a.Undo() == 1 && a.Find(initial[2]) == 1);
    CHECK(!a.CanUndo() && a.Undo() == -1 && a.count == 7);
    CHECK(a.Remove(0) && a.Remove(0) && a.Undo() == 0 && a.Find(initial[2]) == 0);
    CHECK(a.count == 6 && a.Find(initial[1]) == -1 && a.Undo() == -1);
    CHECK(a.Restore() == 1 && a.Find(initial[1]) == 6 && a.Restore() == 0);
    CHECK(a.Remove(6) && a.Restore() == 1 && !a.CanUndo());

    CHECK(a.Add({Kind::Scene,L"C:\\Collection\\sample.wwp"})==7);
    CHECK(a.Save(f.path) && b.Load(f.path) && b.Find(L"C:\\Collection\\sample.wwp")==7);
    CHECK(a.Remove(7));
    Source missing{Kind::Video};
    CHECK(SUCCEEDED(StringCchPrintfW(missing.path, ARRAYSIZE(missing.path),
                                     L"%ls\\星空 2026\\夏夜.mp4", f.dir)));
    CHECK(a.Add(missing) == 7 && a.count == 8);
    Source same = missing;
    CharUpperBuffW(same.path, DWORD(std::wcslen(same.path)));
    CHECK(a.Add(same) == 7 && a.Find(same.path) == 7 && a.count == 8);
    CHECK(a.Remove(7) && a.Add(same) == 7 && !a.CanUndo());
    CHECK(a.Move(7, 0));
    a.sort = 2;
    CHECK(a.Save(f.path) && b.Load(f.path) && b.count == 8 && b.sort == 2);
    CHECK(b.Find(missing.path) == 0 && b.items[0].kind == Kind::Video);
    for (int i = 0; i < a.count; ++i) CHECK(!std::wcscmp(a.items[i].path, b.items[i].path));

    // Sharing without FILE_SHARE_DELETE prevents the atomic replacement.
    // The original library must still be readable after this failed save.
    HANDLE lock = CreateFileW(f.path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    a.sort = 1;
    const bool saved = a.Save(f.path);
    CloseHandle(lock);
    CHECK(!saved && b.Load(f.path) && b.sort == 2);
    CHECK(a.Save(f.path) && b.Load(f.path) && b.sort == 1);
    a.sort = 3;
    CHECK(!a.Save(f.path));
    a.sort = 0;
    CHECK(b.Remove(0) && b.CanUndo());
    HANDLE corrupt = CreateFileW(f.path, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(corrupt != INVALID_HANDLE_VALUE);
    DWORD n;
    const WORD invalid = 0xffff;
    // Alter the first path's drive letter, leaving the stored checksum intact.
    bool changed = SetFilePointer(corrupt, 12, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                   WriteFile(corrupt, &invalid, sizeof(invalid), &n, nullptr) && n == sizeof(invalid);
    CloseHandle(corrupt);
    CHECK(changed && !b.Load(f.path) && b.count == 7 && b.sort == 1 && b.CanUndo());
    CHECK(b.Undo() == 0 && b.Find(missing.path) == 0);
    corrupt = CreateFileW(f.path, GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING, 0, nullptr);
    CHECK(corrupt != INVALID_HANDLE_VALUE);
    CloseHandle(corrupt);
    CHECK(!b.Load(f.path) && b.count == 8);

    while (a.count) CHECK(a.Remove(a.count - 1));
    CHECK(a.Save(f.path) && b.Load(f.path) && !b.count && !b.CanUndo() && b.sort == 0);
    CHECK(b.Restore() == 7);
    for (int i = 0; i < Library::limit; ++i) {
        Source file{Kind::Image};
        CHECK(SUCCEEDED(StringCchPrintfW(file.path, ARRAYSIZE(file.path), L"%ls\\%d.png", f.dir, i)));
        CHECK(a.Add(file) == i);
    }
    CHECK(a.Add(missing) == -1 && a.Add(a.items[0]) == 0);
    CHECK(a.Save(f.path) && b.Load(f.path) && b.count == Library::limit);
    CHECK(b.Remove(Library::limit - 1) && b.Undo() == Library::limit - 1);
    CHECK(!b.Move(0, Library::limit) && b.count == Library::limit);
    return true;
}
} // namespace

int main() {
    if (!Run()) return 1;
    std::puts("Library checks passed");
    return 0;
}
