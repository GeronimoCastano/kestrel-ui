cmake_minimum_required(VERSION 3.24)
project(kui_android LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(VCPKG_ROOT "$ENV{VCPKG_ROOT}" CACHE PATH "vcpkg root")
set(VCPKG_TRIPLET "arm64-android" CACHE STRING "vcpkg triplet")
set(VCPKG_PREFIX "${VCPKG_ROOT}/installed/${VCPKG_TRIPLET}")

list(APPEND CMAKE_PREFIX_PATH "${VCPKG_PREFIX}")
find_package(SDL3 CONFIG REQUIRED)
find_package(Freetype REQUIRED)
find_package(harfbuzz CONFIG REQUIRED)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/sources.cmake)
add_library(kui STATIC
    ${KUI_PORTABLE_SOURCES}
    ../../../third_party/quickjs/dtoa.c
    ../../../third_party/quickjs/libregexp.c
    ../../../third_party/quickjs/libunicode.c
    ../../../third_party/quickjs/quickjs.c
    ../../../engine/src/platform/biometry_stub.c
    ../../../engine/src/platform/microphone_stub.c
    ../../../engine/src/platform/menu_stub.c
    ../../../engine/src/platform/native_ui_android.c
    ../../../engine/src/platform/scroll_stub.c
    ../../../engine/src/platform/accessibility_android.c
    ../../../engine/src/platform/tooltip_stub.c
    ../../../engine/src/platform/text_fallback_stub.c
    ../../../engine/src/platform/text_fallback_android.c
    ../../../engine/src/platform/chrome_android.c
    ../../../engine/src/platform/instrument_synth.c
    ../../../engine/src/platform/secret_android.c
    ../../../engine/src/platform/system_android.c
    ../../../engine/src/media/player_android.c
    ../../../engine/src/media/now_android.c
    ../../../engine/src/web/web_android.c
    ../../../engine/src/store/store_android.c
)

target_include_directories(kui
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/quickjs
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/nanosvg
    PRIVATE ${VCPKG_PREFIX}/include
    PRIVATE ${VCPKG_PREFIX}/include/freetype2
    PRIVATE ${VCPKG_PREFIX}/include/harfbuzz
    PRIVATE ${VCPKG_PREFIX}/include/fribidi
)
target_compile_definitions(kui PRIVATE KUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../.." _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(kui PRIVATE _GNU_SOURCE)
target_compile_options(kui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype android log)
target_link_libraries(kui PRIVATE
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
)

# WebP artwork decodes through libwebp where the build finds it (vcpkg install libwebp).
find_package(WebP CONFIG QUIET)
if(WebP_FOUND)
    target_compile_definitions(kui PRIVATE KUI_HAVE_WEBP)
    target_link_libraries(kui PRIVATE WebP::webp)
endif()
