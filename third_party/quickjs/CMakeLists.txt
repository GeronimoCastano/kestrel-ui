cmake_minimum_required(VERSION 3.16)
project(kui_quickjs LANGUAGES C)

add_library(kui_quickjs STATIC
    dtoa.c
    libregexp.c
    libunicode.c
    quickjs.c
)
target_include_directories(kui_quickjs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(kui_quickjs PRIVATE _GNU_SOURCE)
set_target_properties(kui_quickjs PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
if(WIN32)
    target_compile_definitions(kui_quickjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
else()
    target_link_libraries(kui_quickjs PUBLIC m)
endif()
find_package(Threads REQUIRED)
target_link_libraries(kui_quickjs PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
