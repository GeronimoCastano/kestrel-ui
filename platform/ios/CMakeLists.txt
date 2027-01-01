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


add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/yoga/yoga ${CMAKE_BINARY_DIR}/yoga)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/quickjs ${CMAKE_BINARY_DIR}/quickjs)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(APPEND KUI_ACCESSIBILITY ../../engine/src/platform/accessibility_macos.m)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/../../engine/sources.cmake)

# StoreKit's current interface exists for Swift alone. Swift's own libraries are part of iOS.
set(KUI_STORE_SWIFT "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/src/store/store_apple.swift")
set(KUI_STORE_OBJECT "${CMAKE_BINARY_DIR}/store_apple.o")
if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    set(_store_target "arm64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}-simulator")
    set(_store_sdk iphonesimulator)
else()
    set(_store_target "arm64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}")
    set(_store_sdk iphoneos)
endif()
add_custom_command(OUTPUT "${KUI_STORE_OBJECT}"
    COMMAND xcrun --sdk ${_store_sdk} swiftc -c -O -parse-as-library -swift-version 5 -module-name KuiStore
        -target ${_store_target} -module-cache-path "${CMAKE_BINARY_DIR}/swift-modules" "${KUI_STORE_SWIFT}" -o "${KUI_STORE_OBJECT}"
    DEPENDS "${KUI_STORE_SWIFT}" VERBATIM)
set_source_files_properties("${KUI_STORE_OBJECT}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
add_library(kui STATIC
    ${KUI_PORTABLE_SOURCES}
    ${KUI_STORE_OBJECT}
    ../../engine/src/net/http_apple.m ../../engine/src/net/socket_apple.m
    ../../engine/src/media/decode_apple.m
    ../../engine/src/media/camera_apple.m
    ../../engine/src/media/player_apple.m
    ../../engine/src/media/now_apple.m
    ../../engine/src/web/web_apple.m
    ../../engine/src/platform/biometry_apple.m
    ../../engine/src/platform/microphone_apple.m
    ../../engine/src/platform/menu_stub.c
    ../../engine/src/platform/native_ui_uikit.m
    ../../engine/src/platform/scroll_uikit.m
    ../../engine/src/platform/text_uikit.m
    ../../engine/src/platform/accessibility_uikit.m
    ../../engine/src/platform/tooltip_stub.c
    ../../engine/src/platform/text_fallback_apple.m
    ../../engine/src/platform/system_font_apple.m
    ../../engine/src/platform/chrome_uikit.m
    ../../engine/src/platform/signin_uikit.m
    ../../engine/src/platform/system_apple.m
    ../../engine/src/push/push_apple.m
    ../../engine/src/platform/instrument_synth.c
    ../../engine/src/platform/secret_apple.c
    ../../engine/src/platform/speech_apple.m
    ${KUI_ACCESSIBILITY}
)
set_source_files_properties(../../engine/src/net/http_apple.m ../../engine/src/net/socket_apple.m ../../engine/src/media/decode_apple.m ../../engine/src/media/camera_apple.m ../../engine/src/media/player_apple.m ../../engine/src/media/now_apple.m ../../engine/src/web/web_apple.m ../../engine/src/platform/system_font_apple.m ../../engine/src/platform/text_fallback_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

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
target_link_libraries(kui PUBLIC SDL3::SDL3 PRIVATE yogacore ${VCPKG_PREFIX}/lib/libharfbuzz.a ${VCPKG_PREFIX}/lib/libfreetype.a kui_quickjs)
target_link_libraries(kui PRIVATE
    ${VCPKG_PREFIX}/lib/libfribidi.a
    ${VCPKG_PREFIX}/lib/libunibreak.a
    ${VCPKG_PREFIX}/lib/libsqlite3.a
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework CoreText"
    "-framework UserNotifications"
    "-framework Security"
)

# UIKit native control coordinators use explicit ARC bridge ownership.
set_source_files_properties(../../engine/src/platform/native_ui_uikit.m ../../engine/src/platform/scroll_uikit.m ../../engine/src/platform/text_uikit.m ../../engine/src/platform/accessibility_uikit.m ../../engine/src/platform/chrome_uikit.m ../../engine/src/platform/signin_uikit.m ../../engine/src/platform/system_apple.m ../../engine/src/platform/speech_apple.m ../../engine/src/push/push_apple.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
