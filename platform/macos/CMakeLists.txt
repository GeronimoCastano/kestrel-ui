cmake_minimum_required(VERSION 3.24)
project(kui_macos LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(VCPKG_ROOT "$ENV{VCPKG_ROOT}" CACHE PATH "vcpkg root")
set(VCPKG_TRIPLET "x64-osx" CACHE STRING "vcpkg triplet")
set(VCPKG_PREFIX "${VCPKG_ROOT}/installed/${VCPKG_TRIPLET}")

list(APPEND CMAKE_PREFIX_PATH "${VCPKG_PREFIX}")
find_package(SDL3 CONFIG REQUIRED)
find_package(Freetype REQUIRED)
find_package(harfbuzz CONFIG REQUIRED)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(APPEND KUI_ACCESSIBILITY ../../engine/src/platform/accessibility_macos.m)
    set_source_files_properties(${KUI_ACCESSIBILITY} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/native_ui_appkit.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/text_fallback_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/system_font_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

add_library(kui STATIC
    ../../engine/src/app.c
    ../../engine/src/input/focus.c
    ../../engine/src/input/glide.c
    ../../engine/src/input/selection.c
    ../../engine/src/net/http.c
    ../../engine/src/media/decode.c
    ../../engine/src/layout.c
    ../../engine/src/render.c
    ../../engine/src/raster.c
    ../../engine/src/text.c
    ../../engine/src/db.c
    ../../engine/src/worker.c
    ../../engine/src/biometry.c
    ../../engine/src/menu.c
    ../../engine/src/dom.c
    ../../engine/src/js.c
    ../../third_party/quickjs/dtoa.c
    ../../third_party/quickjs/libregexp.c
    ../../third_party/quickjs/libunicode.c
    ../../third_party/quickjs/quickjs.c
    ../../engine/src/audio.c
    ../../engine/src/camera.c
    ../../engine/src/git.c
    ../../engine/src/pty.c
    ../../engine/src/lsp.c
    ../../engine/src/ts_highlight.c
    ../../third_party/tree-sitter/lib/src/lib.c
    ../../third_party/tree-sitter-c/src/parser.c
    ../../engine/src/mock.c
    ../../engine/src/headless.c
    ../../engine/src/gpu/device.c
    ../../engine/src/image.c
    ../../engine/src/platform/sdl3.c
    ../../engine/src/net/http_apple.m
    ../../engine/src/media/decode_apple.m
    ../../engine/src/platform/biometry_apple.m
    ../../engine/src/platform/menu_apple.m
    ../../engine/src/platform/native_ui_appkit.m
    ../../engine/src/platform/scroll_macos.m
    ../../engine/src/platform/tooltip_apple.m
    ../../engine/src/platform/text_fallback_apple.m
    ../../engine/src/platform/system_font_apple.m
    ../../engine/src/platform/chrome_apple.m
    # Kestrel ABI objects: the shared core (handles and registry) plus one per engine source above.
    ../../engine/src/kestrel_abi.c
    ../../engine/src/kestrel_abi_app.c
    ../../engine/src/kestrel_abi_audio.c
    ../../engine/src/kestrel_abi_biometry.c
    ../../engine/src/kestrel_abi_camera.c
    ../../engine/src/kestrel_abi_db.c
    ../../engine/src/kestrel_abi_dom.c
    ../../engine/src/kestrel_abi_git.c
    ../../engine/src/kestrel_abi_js.c
    ../../engine/src/kestrel_abi_lsp.c
    ../../engine/src/kestrel_abi_menu.c
    ../../engine/src/kestrel_abi_mock.c
    ../../engine/src/kestrel_abi_kui_clipboard_set.c
    ../../engine/src/kestrel_abi_pty.c
    ../../engine/src/kestrel_abi_ts_highlight.c
    ../../engine/src/kestrel_abi_net_http.c
    ../../engine/src/kestrel_abi_image.c
    ${KUI_ACCESSIBILITY}
)

target_include_directories(kui
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../engine/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../engine/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/nanosvg
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/tree-sitter/lib/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/tree-sitter/lib/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/tree-sitter-c/src
    PRIVATE ${VCPKG_PREFIX}/include
    PRIVATE ${VCPKG_PREFIX}/include/freetype2
    PRIVATE ${VCPKG_PREFIX}/include/harfbuzz
    PRIVATE ${VCPKG_PREFIX}/include/fribidi
)
target_compile_definitions(kui PRIVATE KUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_compile_definitions(kui PRIVATE _GNU_SOURCE)
target_compile_options(kui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype)
target_link_libraries(kui PRIVATE "-framework AppKit"
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
)

set_source_files_properties(../../engine/src/platform/scroll_macos.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
