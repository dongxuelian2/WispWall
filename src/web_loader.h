#pragma once
#include <WebView2.h>
#include <shlwapi.h>

using CreateEnvironment = decltype(&CreateCoreWebView2EnvironmentWithOptions);

inline CreateEnvironment WebLoader() {
#ifdef _MSC_VER
    return CreateCoreWebView2EnvironmentWithOptions;
#else
    // Keep the loader mapped for pending asynchronous completions. Never
    // search PATH, the working directory, or the wallpaper's own directory.
    static CreateEnvironment create;
    if (!create) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!n || n >= MAX_PATH || !PathRemoveFileSpecW(path) ||
            !PathAppendW(path, L"WebView2Loader.dll")) return nullptr;
        HMODULE dll = LoadLibraryExW(path, nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (dll) create = reinterpret_cast<CreateEnvironment>(
            GetProcAddress(dll, "CreateCoreWebView2EnvironmentWithOptions"));
        if (dll && !create) FreeLibrary(dll);
    }
    return create;
#endif
}
