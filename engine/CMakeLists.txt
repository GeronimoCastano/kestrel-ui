option(KUI_APPKIT_PROTOTYPE "Draw into an AppKit window without SDL video (macOS measurement prototype)" OFF)
if(KUI_APPKIT_PROTOTYPE AND NOT (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
    message(FATAL_ERROR "KUI_APPKIT_PROTOTYPE is available on macOS only")
endif()

add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)

add_library(kui STATIC
    src/app.c
    src/input/focus.c
    src/input/glide.c
    src/input/selection.c
    src/net/http.c
    src/media/decode.c
    src/layout.c
    src/render.c
    src/raster.c
    src/text.c
    src/db.c
    src/worker.c
    src/biometry.c
    src/menu.c
    src/dom.c
    src/js.c
    src/js_net.c
    src/kestrel_abi.c
    src/kestrel_abi_app.c
    src/kestrel_abi_audio.c
    src/kestrel_abi_biometry.c
    src/kestrel_abi_camera.c
    src/kestrel_abi_db.c
    src/kestrel_abi_dom.c
    src/kestrel_abi_git.c
    src/kestrel_abi_js.c
    src/kestrel_abi_lsp.c
    src/kestrel_abi_menu.c
    src/kestrel_abi_mock.c
    src/kestrel_abi_kui_clipboard_set.c
    src/kestrel_abi_pty.c
    src/kestrel_abi_ts_highlight.c
    src/kestrel_abi_net_http.c
    src/kestrel_abi_image.c
    src/audio.c
    src/camera.c
    src/git.c
    src/pty.c
    src/lsp.c
    src/ts_highlight.c
    ${CMAKE_SOURCE_DIR}/third_party/tree-sitter/lib/src/lib.c
    ${CMAKE_SOURCE_DIR}/third_party/tree-sitter-c/src/parser.c
    src/mock.c
    src/headless.c
    src/gpu/device.c
    src/image.c
    src/paint.c
    src/svgfilter.c
    src/platform/sdl3.c
)

if(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_sources(kui PRIVATE
        src/net/http_apple.m src/media/decode_apple.m
        src/platform/biometry_apple.m
        src/platform/native_ui_uikit.m
        src/platform/scroll_uikit.m
        src/platform/accessibility_uikit.m
        src/platform/chrome_uikit.m
        src/platform/menu_stub.c
        src/platform/tooltip_stub.c
        src/platform/text_fallback_apple.m
        src/platform/system_font_apple.m)
    set_source_files_properties(
        src/net/http_apple.m src/media/decode_apple.m src/platform/biometry_apple.m src/platform/native_ui_uikit.m src/platform/scroll_uikit.m src/platform/accessibility_uikit.m src/platform/chrome_uikit.m
        src/platform/text_fallback_apple.m src/platform/system_font_apple.m
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(kui PRIVATE "-framework LocalAuthentication" "-framework UIKit" "-framework UserNotifications" "-framework CoreText")
elseif(APPLE)
    target_sources(kui PRIVATE src/platform/services_macos.m src/kestrel_abi_platform_services_macos.c
        src/platform/instrument_macos.m src/kestrel_abi_platform_instrument_macos.c)
    set_source_files_properties(src/platform/services_macos.m src/platform/instrument_macos.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-fmodules")
    target_link_libraries(kui PRIVATE "-framework AVFoundation" "-framework Carbon")
    target_sources(kui PRIVATE src/net/http_apple.m src/media/decode_apple.m src/platform/biometry_apple.m src/platform/menu_apple.m src/platform/native_ui_appkit.m src/platform/scroll_macos.m src/platform/tooltip_apple.m src/platform/chrome_apple.m src/platform/text_fallback_apple.m src/platform/system_font_apple.m)
    set_source_files_properties(src/net/http_apple.m src/media/decode_apple.m src/platform/biometry_apple.m src/platform/menu_apple.m src/platform/native_ui_appkit.m src/platform/scroll_macos.m src/platform/tooltip_apple.m src/platform/text_fallback_apple.m src/platform/system_font_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(kui PRIVATE "-framework LocalAuthentication" "-framework AppKit")
    if(KUI_APPKIT_PROTOTYPE)
        target_sources(kui PRIVATE src/platform/appkit_prototype.m)
        set_source_files_properties(src/platform/appkit_prototype.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_compile_definitions(kui PRIVATE KUI_APPKIT_PROTOTYPE=1)
    endif()
else()
    target_sources(kui PRIVATE src/platform/biometry_stub.c src/platform/menu_stub.c src/platform/native_ui_stub.c src/platform/scroll_stub.c src/platform/tooltip_stub.c src/platform/text_fallback_stub.c src/platform/chrome_stub.c)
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
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE Freetype::Freetype yogacore PkgConfig::HARFBUZZ PkgConfig::LIBUNIBREAK PkgConfig::FRIBIDI sqlite3 kui_quickjs)
if(UNIX)
    target_link_libraries(kui PRIVATE m)
endif()
if(NOT APPLE)
    # HTTP goes through libcurl where the build finds it; without it requests fail with status 0.
    find_package(CURL QUIET)
    if(CURL_FOUND)
        target_compile_definitions(kui PRIVATE KUI_HAVE_CURL)
        target_link_libraries(kui PRIVATE CURL::libcurl)
    endif()
    # WebP artwork decodes through libwebp where the build finds it; Apple platforms use ImageIO.
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(KUI_WEBP QUIET IMPORTED_TARGET libwebp)
        if(KUI_WEBP_FOUND)
            target_compile_definitions(kui PRIVATE KUI_HAVE_WEBP)
            target_link_libraries(kui PRIVATE PkgConfig::KUI_WEBP)
        endif()
    endif()
    if(WIN32)
        target_link_libraries(kui PRIVATE ws2_32 bcrypt)
    endif()
endif()
