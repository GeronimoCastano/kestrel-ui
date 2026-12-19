cmake_minimum_required(VERSION 3.24)
project(kui_ios LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(VCPKG_ROOT "$ENV{VCPKG_ROOT}" CACHE PATH "vcpkg root")
set(VCPKG_TRIPLET "arm64-ios" CACHE STRING "vcpkg triplet")
set(VCPKG_PREFIX "${VCPKG_ROOT}/installed/${VCPKG_TRIPLET}")

list(APPEND CMAKE_PREFIX_PATH "${VCPKG_PREFIX}")
find_package(SDL3 CONFIG REQUIRED)
find_package(Freetype REQUIRED)
find_package(harfbuzz CONFIG REQUIRED)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs ${CMAKE_BINARY_DIR}/quickjs)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(APPEND KUI_ACCESSIBILITY ../../engine/src/platform/accessibility_macos.m)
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
    ../../engine/src/audio.c
    ../../engine/src/mock.c
    ../../engine/src/headless.c
    ../../engine/src/gpu/device.c
    ../../engine/src/image.c
    ../../engine/src/paint.c
    ../../engine/src/svgfilter.c
    ../../engine/src/platform/sdl3.c
    ../../engine/src/net/http_apple.m
    ../../engine/src/media/decode_apple.m
    ../../engine/src/platform/biometry_apple.m
    ../../engine/src/platform/menu_stub.c
    ../../engine/src/platform/native_ui_uikit.m
    ../../engine/src/platform/scroll_uikit.m
    ../../engine/src/platform/accessibility_uikit.m
    ../../engine/src/platform/tooltip_stub.c
    ../../engine/src/platform/text_fallback_apple.m
    ../../engine/src/platform/system_font_apple.m
    ../../engine/src/platform/chrome_uikit.m
    # Kestrel ABI objects that iOS apps link. Camera, git, LSP, PTY and tree-sitter
    # highlighting are desktop-only and are not built here.
    ../../engine/src/kestrel_abi.c
    ../../engine/src/kestrel_abi_app.c
    ../../engine/src/kestrel_abi_audio.c
    ../../engine/src/kestrel_abi_biometry.c
    ../../engine/src/kestrel_abi_db.c
    ../../engine/src/kestrel_abi_dom.c
    ../../engine/src/kestrel_abi_js.c
    ../../engine/src/kestrel_abi_menu.c
    ../../engine/src/kestrel_abi_mock.c
    ../../engine/src/kestrel_abi_kui_clipboard_set.c
    ../../engine/src/kestrel_abi_net_http.c
    ../../engine/src/kestrel_abi_image.c
    ${KUI_ACCESSIBILITY}
)
set_source_files_properties(../../engine/src/net/http_apple.m ../../engine/src/media/decode_apple.m ../../engine/src/platform/system_font_apple.m ../../engine/src/platform/text_fallback_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

target_include_directories(kui
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../engine/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../engine/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/nanosvg
    PRIVATE ${VCPKG_PREFIX}/include
    PRIVATE ${VCPKG_PREFIX}/include/freetype2
    PRIVATE ${VCPKG_PREFIX}/include/harfbuzz
    PRIVATE ${VCPKG_PREFIX}/include/fribidi
)
target_compile_definitions(kui PRIVATE KUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_compile_definitions(kui PRIVATE _GNU_SOURCE)
target_compile_options(kui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype kui_quickjs)
target_link_libraries(kui PRIVATE
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework CoreText"
    "-framework UserNotifications"
)

# UIKit native control coordinators use explicit ARC bridge ownership.
set_source_files_properties(../../engine/src/platform/native_ui_uikit.m ../../engine/src/platform/scroll_uikit.m ../../engine/src/platform/accessibility_uikit.m ../../engine/src/platform/chrome_uikit.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
