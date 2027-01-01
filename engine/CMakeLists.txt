option(KUI_APPKIT_PROTOTYPE "Draw into an AppKit window without SDL video (macOS measurement prototype)" OFF)
if(KUI_APPKIT_PROTOTYPE AND NOT (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
    message(FATAL_ERROR "KUI_APPKIT_PROTOTYPE is available on macOS only")
endif()

add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)

include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)
add_library(kui STATIC
    ${KUI_PORTABLE_SOURCES}
    ${KUI_DESKTOP_SOURCES}
)

if(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_sources(kui PRIVATE
        src/net/http_apple.m src/net/socket_apple.m src/media/decode_apple.m src/media/camera_apple.m src/media/player_apple.m src/media/now_apple.m src/web/web_apple.m src/push/push_apple.m
        src/platform/biometry_apple.m
        src/platform/microphone_apple.m
        src/platform/instrument_synth.c
        src/platform/native_ui_uikit.m
        src/platform/scroll_uikit.m
        src/platform/text_uikit.m
        src/platform/accessibility_uikit.m
        src/platform/chrome_uikit.m
        src/platform/signin_uikit.m
        src/platform/system_apple.m
        src/platform/speech_apple.m
        src/platform/menu_stub.c
        src/platform/tooltip_stub.c
        src/platform/text_fallback_apple.m
        src/platform/system_font_apple.m
        src/platform/secret_apple.c)
    set_source_files_properties(
        src/net/http_apple.m src/net/socket_apple.m src/media/decode_apple.m src/media/camera_apple.m src/media/player_apple.m src/media/now_apple.m src/web/web_apple.m src/push/push_apple.m src/platform/biometry_apple.m src/platform/microphone_apple.m src/platform/native_ui_uikit.m src/platform/scroll_uikit.m src/platform/text_uikit.m src/platform/accessibility_uikit.m src/platform/chrome_uikit.m src/platform/signin_uikit.m src/platform/system_apple.m src/platform/speech_apple.m
        src/platform/text_fallback_apple.m src/platform/system_font_apple.m
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(kui PRIVATE "-framework LocalAuthentication" "-framework UIKit" "-framework UserNotifications" "-framework CoreText" "-framework Security")
elseif(APPLE)
    target_sources(kui PRIVATE src/platform/services_macos.m src/kestrel_abi_platform_services_macos.c
        src/platform/instrument_macos.m)
    set_source_files_properties(src/platform/services_macos.m src/platform/instrument_macos.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-fmodules")
    target_link_libraries(kui PRIVATE "-framework AVFoundation" "-framework Carbon")
    target_sources(kui PRIVATE src/net/http_apple.m src/net/socket_apple.m src/media/decode_apple.m src/media/camera_apple.m src/media/player_apple.m src/media/now_apple.m src/web/web_apple.m src/push/push_apple.m src/platform/biometry_apple.m src/platform/microphone_apple.m src/platform/system_apple.m src/platform/speech_apple.m src/platform/desktop_apple.m src/platform/menu_apple.m src/platform/native_ui_appkit.m src/platform/scroll_macos.m src/platform/tooltip_apple.m src/platform/chrome_apple.m src/platform/text_fallback_apple.m src/platform/system_font_apple.m src/platform/secret_apple.c)
    set_source_files_properties(src/net/http_apple.m src/net/socket_apple.m src/media/decode_apple.m src/media/camera_apple.m src/media/player_apple.m src/media/now_apple.m src/web/web_apple.m src/push/push_apple.m src/platform/biometry_apple.m src/platform/microphone_apple.m src/platform/system_apple.m src/platform/speech_apple.m src/platform/speech_apple.m src/platform/desktop_apple.m src/platform/menu_apple.m src/platform/native_ui_appkit.m src/platform/scroll_macos.m src/platform/tooltip_apple.m src/platform/text_fallback_apple.m src/platform/system_font_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(kui PRIVATE "-framework LocalAuthentication" "-framework AppKit" "-framework Security")
    if(KUI_APPKIT_PROTOTYPE)
        target_sources(kui PRIVATE src/platform/appkit_prototype.m)
        set_source_files_properties(src/platform/appkit_prototype.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_compile_definitions(kui PRIVATE KUI_APPKIT_PROTOTYPE=1)
    endif()
else()
    target_sources(kui PRIVATE src/platform/instrument_synth.c src/platform/microphone_stub.c src/platform/menu_stub.c src/platform/native_ui_stub.c src/platform/scroll_stub.c src/platform/tooltip_stub.c src/platform/text_fallback_stub.c src/platform/chrome_stub.c)
endif()

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_sources(kui PRIVATE src/platform/accessibility_macos.m)
    # Kestrel consumers link the archive directly, bypassing CMake's usage
    # requirements. The adapter carries its AppKit linker metadata itself.
    set_source_files_properties(src/platform/accessibility_macos.m PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(kui PRIVATE "-framework AppKit")
endif()

target_include_directories(kui
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/tree-sitter/lib/include
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/nanosvg
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/tree-sitter-c/src
)

target_compile_definitions(kui PRIVATE KUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    KUI_INSTALL_DIR="${CMAKE_INSTALL_PREFIX}/share/kestrel-ui")
if(MSVC)
    target_compile_definitions(kui PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(kui PRIVATE /W4)
else()
    target_compile_options(kui PRIVATE -Wall -Wextra -Werror)
endif()
# Microsoft's linker does not search the folder of the packages, so the library needs its whole path.
set(KUI_SQLITE sqlite3)
if(WIN32)
    find_package(SQLite3 REQUIRED)
    set(KUI_SQLITE ${SQLite3_LIBRARIES})
endif()
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE Freetype::Freetype yogacore PkgConfig::HARFBUZZ PkgConfig::LIBUNIBREAK PkgConfig::FRIBIDI ${KUI_SQLITE} kui_quickjs)
if(UNIX)
    target_link_libraries(kui PRIVATE m)
endif()
if(NOT APPLE)
    # HTTP goes through WinHTTP on Windows, else through libcurl where the build finds it; without
    # it requests fail with status 0.
    if(NOT WIN32)
        find_package(CURL QUIET)
        if(CURL_FOUND)
            target_compile_definitions(kui PRIVATE KUI_HAVE_CURL)
            target_link_libraries(kui PRIVATE CURL::libcurl)
        endif()
    endif()
    # Linux decodes WebP through libwebp where the build finds it; the other systems have their own decoder.
    if(NOT WIN32 AND NOT ANDROID)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(KUI_WEBP QUIET IMPORTED_TARGET libwebp)
            if(KUI_WEBP_FOUND)
                target_compile_definitions(kui PRIVATE KUI_HAVE_WEBP)
                target_link_libraries(kui PRIVATE PkgConfig::KUI_WEBP)
            endif()
        endif()
    endif()
    if(NOT ANDROID)
        target_sources(kui PRIVATE src/platform/accessibility_kit.c)
        include(${CMAKE_CURRENT_SOURCE_DIR}/accesskit.cmake)
    endif()
    if(WIN32)
        target_sources(kui PRIVATE src/net/http_win32.c src/net/socket_win32.c src/platform/secret_win32.c src/platform/system_win32.c src/platform/speech_win32.c src/platform/desktop_win32.c src/media/decode_win32.c src/media/player_win32.c src/media/now_win32.c src/web/web_win32.c src/platform/text_fallback_win32.cpp)
        target_link_libraries(kui PRIVATE dwmapi dwrite ws2_32 bcrypt winhttp winmm crypt32 mfuuid windowscodecs ole32 oleaut32 uuid)
        include(${CMAKE_CURRENT_SOURCE_DIR}/webview2.cmake)
    elseif(ANDROID)
        target_sources(kui PRIVATE src/platform/secret_android.c src/platform/system_android.c src/platform/speech_android.c src/media/decode_android.c src/media/player_android.c src/media/now_android.c src/web/web_android.c src/platform/text_fallback_android.c)
    else()
        # libsecret and fontconfig are opened at run time, so the engine needs only the dynamic loader.
        target_sources(kui PRIVATE src/platform/secret_linux.c src/platform/system_linux.c src/platform/speech_linux.c src/platform/desktop_linux.c src/media/player_linux.c src/media/now_linux.c src/web/web_linux.c src/platform/text_fallback_linux.c)
        target_link_libraries(kui PRIVATE ${CMAKE_DL_LIBS})
    endif()
endif()
