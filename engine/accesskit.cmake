# The library that joins an app to screen readers on Windows and Linux. The build fetches it once; an app
# loads it at run time from its own folder, or from KUI_ACCESSKIT_FOLDER while it is being developed.
set(KUI_ACCESSKIT_FOLDER "${CMAKE_BINARY_DIR}/accesskit" CACHE PATH "Folder with AccessKit's library")
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    string(TOLOWER "${CMAKE_SYSTEM_NAME}" _accesskit_system)
    set(_accesskit_arch "${CMAKE_SYSTEM_PROCESSOR}")
    if(NOT _accesskit_arch)
        set(_accesskit_arch x86_64)
    endif()
    execute_process(
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/../tools/package/accesskit.py
            ${_accesskit_system} ${_accesskit_arch} ${KUI_ACCESSKIT_FOLDER}
        RESULT_VARIABLE _accesskit_result)
endif()
if(NOT Python3_FOUND OR NOT _accesskit_result EQUAL 0)
    message(WARNING "AccessKit is missing, so screen readers cannot read apps from this build. "
        "Run tools/package/accesskit.py, or pass KUI_ACCESSKIT_FOLDER.")
endif()
target_compile_definitions(kui PRIVATE KUI_ACCESSKIT_FOLDER="${KUI_ACCESSKIT_FOLDER}")
