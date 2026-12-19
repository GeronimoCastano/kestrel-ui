cmake_minimum_required(VERSION 3.24)
project(kui_windows LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(VCPKG_ROOT "$ENV{VCPKG_ROOT}" CACHE PATH "vcpkg root")
set(VCPKG_TRIPLET "x64-mingw-static" CACHE STRING "vcpkg triplet")
set(VCPKG_PREFIX "${VCPKG_ROOT}/installed/${VCPKG_TRIPLET}")

list(APPEND CMAKE_PREFIX_PATH "${VCPKG_PREFIX}")
find_package(SDL3 CONFIG REQUIRED)
find_package(Freetype REQUIRED)
find_package(harfbuzz CONFIG REQUIRED)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)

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
    ../../engine/src/js_net.c
    ../../engine/src/paint.c
    ../../engine/src/svgfilter.c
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
    ../../engine/src/platform/biometry_stub.c
    ../../engine/src/platform/menu_win32.c
    ../../engine/src/platform/native_ui_win32.c
    ../../engine/src/platform/scroll_stub.c
    ../../engine/src/platform/tooltip_stub.c
    ../../engine/src/platform/text_fallback_stub.c
    ../../engine/src/platform/chrome_win32.c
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
target_compile_definitions(kui PRIVATE KUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../.." _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(kui PRIVATE _GNU_SOURCE)
target_compile_options(kui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(kui PUBLIC SDL3::SDL3 dwmapi comdlg32 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype)
target_link_libraries(kui PRIVATE
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
)

# HTTP: libcurl from vcpkg when installed (vcpkg install curl); the loopback listener needs Winsock.
find_package(CURL CONFIG QUIET)
if(CURL_FOUND)
    target_compile_definitions(kui PRIVATE KUI_HAVE_CURL)
    target_link_libraries(kui PRIVATE CURL::libcurl)
endif()
target_link_libraries(kui PRIVATE ws2_32 bcrypt)
# WebP artwork decodes through libwebp where the build finds it (vcpkg install libwebp).
# Only the target triplet's copy: a host package (Homebrew's, on a Mac cross build) is not Windows code.
find_package(WebP CONFIG QUIET PATHS "${VCPKG_PREFIX}" NO_DEFAULT_PATH)
if(WebP_FOUND)
    target_compile_definitions(kui PRIVATE KUI_HAVE_WEBP)
    target_link_libraries(kui PRIVATE WebP::webp)
endif()
