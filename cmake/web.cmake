option(WISPWALL_WEB "Include the on-demand WebView2 renderer" ON)
if(NOT WISPWALL_WEB)
    return()
endif()

set(WISPWALL_WEBVIEW2_PACKAGE "" CACHE FILEPATH "Offline Microsoft.Web.WebView2 1.0.2903.40 nupkg")
set(webview2_hash ef128016dd1e51c59178c827ed5b8aa3322c57afa8675d930f8109505542ad74)
set(webview2_pkg "${WISPWALL_WEBVIEW2_PACKAGE}")
if(NOT webview2_pkg)
    set(webview2_pkg "${CMAKE_BINARY_DIR}/webview2.nupkg")
    file(DOWNLOAD
        https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.2903.40/microsoft.web.webview2.1.0.2903.40.nupkg
        "${webview2_pkg}" EXPECTED_HASH SHA256=${webview2_hash} TLS_VERIFY ON)
else()
    file(SHA256 "${webview2_pkg}" actual_hash)
    if(NOT actual_hash STREQUAL webview2_hash)
        message(FATAL_ERROR "WebView2 SDK checksum mismatch")
    endif()
endif()

if(CMAKE_GENERATOR_PLATFORM MATCHES "[Aa][Rr][Mm]64" OR
   CMAKE_CXX_COMPILER_TARGET MATCHES "aarch64" OR
   CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
    set(webview2_arch arm64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(webview2_arch x64)
else()
    set(webview2_arch x86)
endif()

set(webview2_dir "${CMAKE_BINARY_DIR}/webview2")
set(webview2_lib "build/native/${webview2_arch}")
if(MSVC)
    set(webview2_loader WebView2LoaderStatic.lib)
else()
    # Microsoft's static loader relies on the MSVC C++ ABI and runtime.
    set(webview2_loader WebView2Loader.dll)
endif()
file(ARCHIVE_EXTRACT INPUT "${webview2_pkg}" DESTINATION "${webview2_dir}" PATTERNS
    build/native/include/WebView2.h "${webview2_lib}/${webview2_loader}" LICENSE.txt NOTICE.txt)

function(wispwall_add_webview2 target)
    target_compile_definitions(${target} PRIVATE WISPWALL_WEB=1 _WIN32_WINNT=0x0A00)
    target_include_directories(${target} SYSTEM PRIVATE "${webview2_dir}/build/native/include")
    target_link_libraries(${target} PRIVATE ole32 shell32 shlwapi user32 uuid)
    set(loader "${webview2_dir}/${webview2_lib}/${webview2_loader}")
    if(MSVC)
        target_link_libraries(${target} PRIVATE "${loader}" version advapi32)
    else()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${loader}" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
    foreach(notice LICENSE NOTICE)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${webview2_dir}/${notice}.txt" "$<TARGET_FILE_DIR:${target}>/WebView2-${notice}.txt"
            VERBATIM)
    endforeach()
endfunction()

wispwall_add_webview2(WispWall)
