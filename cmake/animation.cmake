include(FetchContent)

add_library(wisp_animation INTERFACE)
target_link_libraries(wisp_animation INTERFACE user32 gdi32 ole32 windowscodecs)
target_link_libraries(WispWall PRIVATE wisp_animation)

option(WISPWALL_WEBP "Include the static WebP animation decoder" ON)
if(WISPWALL_WEBP)
    set(BUILD_SHARED_LIBS OFF)
    set(WEBP_USE_THREAD OFF CACHE BOOL "" FORCE)
    foreach(feature ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP
                    WEBPINFO LIBWEBPMUX WEBPMUX EXTRAS)
        set(WEBP_BUILD_${feature} OFF CACHE BOOL "" FORCE)
    endforeach()
    FetchContent_Declare(wisp_webp
        URL https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz
        URL_HASH SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(wisp_webp)
    if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
        foreach(component webpdecoder webpdemux webpdspdecode webputilsdecode webpdecode)
            if(TARGET ${component})
                target_compile_options(${component} PRIVATE "$<$<CONFIG:Release>:-Oz>")
            endif()
        endforeach()
    endif()

    # The upstream demux target normally pulls in an encoder too.
    set_target_properties(webpdemux PROPERTIES
        LINK_LIBRARIES webpdecoder INTERFACE_LINK_LIBRARIES webpdecoder)
    target_include_directories(wisp_animation SYSTEM INTERFACE "${wisp_webp_SOURCE_DIR}/src")
    target_compile_definitions(wisp_animation INTERFACE WISPWALL_WEBP=1)
    target_link_libraries(wisp_animation INTERFACE webpdemux)
    foreach(notice COPYING PATENTS)
        add_custom_command(TARGET WispWall POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${wisp_webp_SOURCE_DIR}/${notice}"
                "$<TARGET_FILE_DIR:WispWall>/libwebp-${notice}.txt"
            VERBATIM)
    endforeach()
endif()

if(BUILD_TESTING)
    add_executable(animation_test tests/animation.cpp src/animation.cpp)
    target_compile_features(animation_test PRIVATE cxx_std_17)
    target_link_libraries(animation_test PRIVATE wisp_animation)
    add_test(NAME animation COMMAND animation_test)
endif()
