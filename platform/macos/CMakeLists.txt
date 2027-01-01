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
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs ${CMAKE_BINARY_DIR}/quickjs)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(APPEND KUI_ACCESSIBILITY ../../engine/src/platform/accessibility_macos.m)
    set_source_files_properties(${KUI_ACCESSIBILITY} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/native_ui_appkit.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/text_fallback_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(../../engine/src/platform/system_font_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/../../engine/sources.cmake)
add_library(kui STATIC
    ${KUI_PORTABLE_SOURCES}
    ${KUI_DESKTOP_SOURCES}
    ../../engine/src/net/http_apple.m
    ../../engine/src/net/socket_apple.m
    ../../engine/src/media/decode_apple.m
    ../../engine/src/media/camera_apple.m
    ../../engine/src/media/player_apple.m
    ../../engine/src/media/now_apple.m
    ../../engine/src/web/web_apple.m
    ../../engine/src/platform/biometry_apple.m
    ../../engine/src/platform/microphone_apple.m
    ../../engine/src/platform/system_apple.m
    ../../engine/src/platform/desktop_apple.m
    ../../engine/src/platform/menu_apple.m
    ../../engine/src/platform/native_ui_appkit.m
    ../../engine/src/platform/scroll_macos.m
    ../../engine/src/platform/tooltip_apple.m
    ../../engine/src/platform/text_fallback_apple.m
    ../../engine/src/platform/system_font_apple.m
    ../../engine/src/platform/chrome_apple.m
    ../../engine/src/platform/secret_apple.c
    ../../engine/src/platform/speech_apple.m
    ../../engine/src/kestrel_abi_platform_services_macos.c
    ../../engine/src/platform/services_macos.m
    ../../engine/src/platform/instrument_macos.m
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
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE yogacore harfbuzz::harfbuzz Freetype::Freetype kui_quickjs)
target_link_libraries(kui PRIVATE "-framework AppKit" "-framework Security"
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
)

set_source_files_properties(../../engine/src/net/socket_apple.m ../../engine/src/media/camera_apple.m ../../engine/src/platform/scroll_macos.m ../../engine/src/platform/system_apple.m ../../engine/src/platform/speech_apple.m ../../engine/src/platform/desktop_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
set_source_files_properties(../../engine/src/platform/services_macos.m ../../engine/src/platform/instrument_macos.m
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-fmodules")
