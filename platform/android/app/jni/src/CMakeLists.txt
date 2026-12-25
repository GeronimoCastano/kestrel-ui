cmake_minimum_required(VERSION 3.22)
project(kestrel_ui_music C CXX)

set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../../..)
if(NOT DEFINED ENV{VCPKG_ROOT})
    set(ENV{VCPKG_ROOT} "$ENV{HOME}/vcpkg")
endif()
set(VCPKG $ENV{VCPKG_ROOT}/installed/arm64-android)

# Each APK builds one app's emitted C, build/android/<KUI_APP>.c.
if(NOT KUI_APP)
    set(KUI_APP music)
endif()
# With the app's own files (tools/package/native.py) and the system libraries they name.
foreach(LISTED IN ITEMS NATIVE LIBRARIES)
    string(TOLOWER ${LISTED} NAME)
    set(FILE ${ROOT}/build/android/${KUI_APP}-${NAME}.txt)
    if(EXISTS ${FILE})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FILE})
        file(READ ${FILE} KUI_APP_${LISTED})
        string(STRIP "${KUI_APP_${LISTED}}" KUI_APP_${LISTED})
    endif()
endforeach()
separate_arguments(KUI_APP_LIBRARIES)
add_library(main SHARED ${ROOT}/build/android/${KUI_APP}.c ${KUI_APP_NATIVE})
set_target_properties(main PROPERTIES LINKER_LANGUAGE CXX)

target_include_directories(main PRIVATE
    ${ROOT}/engine/include
    ${VCPKG}/include
    ${VCPKG}/include/freetype2
    ${VCPKG}/include/harfbuzz
    ${VCPKG}/include/fribidi
)
target_compile_definitions(main PRIVATE KUI_SOURCE_DIR="${ROOT}")
target_link_libraries(main PRIVATE
    SDL3-shared
    ${ROOT}/build/android-engine/libkui.a
    ${ROOT}/build/android-engine/yoga/libyogacore.a
    ${VCPKG}/lib/libharfbuzz.a
    ${VCPKG}/lib/libfreetype.a
    ${VCPKG}/lib/libfribidi.a
    ${VCPKG}/lib/libunibreak.a
    ${VCPKG}/lib/libsqlite3.a
    ${VCPKG}/lib/libpng16.a
    ${VCPKG}/lib/libbz2.a
    ${VCPKG}/lib/libbrotlidec.a
    ${VCPKG}/lib/libbrotlicommon.a
    ${VCPKG}/lib/libz.a
    android jnigraphics log ${KUI_APP_LIBRARIES}
    c++_static
)
