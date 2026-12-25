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

include(${CMAKE_CURRENT_SOURCE_DIR}/../../engine/sources.cmake)
add_library(kui STATIC
    ${KUI_PORTABLE_SOURCES}
    ${KUI_DESKTOP_SOURCES}
    ../../third_party/quickjs/dtoa.c
    ../../third_party/quickjs/libregexp.c
    ../../third_party/quickjs/libunicode.c
    ../../third_party/quickjs/quickjs.c
    ../../engine/src/platform/accessibility_kit.c
    ../../engine/src/platform/biometry_stub.c
    ../../engine/src/platform/microphone_stub.c
    ../../engine/src/net/http_win32.c
    ../../engine/src/net/socket_win32.c
    ../../engine/src/platform/menu_win32.c
    ../../engine/src/platform/native_ui_win32.c
    ../../engine/src/platform/scroll_stub.c
    ../../engine/src/platform/tooltip_stub.c
    ../../engine/src/platform/text_fallback_stub.c
    ../../engine/src/platform/text_fallback_win32.cpp
    ../../engine/src/platform/chrome_win32.c
    ../../engine/src/platform/instrument_synth.c
    ../../engine/src/platform/secret_win32.c
    ../../engine/src/platform/system_win32.c
    ../../engine/src/platform/desktop_win32.c
    ../../engine/src/media/player_win32.c
    ../../engine/src/media/now_win32.c
    ../../engine/src/web/web_win32.c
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
include(${CMAKE_CURRENT_SOURCE_DIR}/../../engine/accesskit.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../engine/webview2.cmake)
target_link_libraries(kui PUBLIC SDL3::SDL3 dwmapi dwrite comdlg32 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype)
target_link_libraries(kui PRIVATE
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
)

# HTTP goes through WinHTTP; the loopback listener needs Winsock.
target_link_libraries(kui PRIVATE winhttp ws2_32 bcrypt crypt32 mfuuid windowscodecs ole32 oleaut32 uuid)
# WebP artwork decodes through libwebp where the build finds it (vcpkg install libwebp).
# Only the target triplet's copy: a host package (Homebrew's, on a Mac cross build) is not Windows code.
find_package(WebP CONFIG QUIET PATHS "${VCPKG_PREFIX}" NO_DEFAULT_PATH)
if(WebP_FOUND)
    target_compile_definitions(kui PRIVATE KUI_HAVE_WEBP)
    target_link_libraries(kui PRIVATE WebP::webp)
endif()
