# Microsoft's header and loader for the web view of kui.web. The build fetches them once; an app with a web page
# loads the loader at run time from its own folder, or from KUI_WEBVIEW2_FOLDER while it is being developed.
set(KUI_WEBVIEW2_FOLDER "${CMAKE_BINARY_DIR}/webview2" CACHE PATH "Folder with WebView2's header and loader")
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    set(_webview2_arch "${CMAKE_SYSTEM_PROCESSOR}")
    if(NOT _webview2_arch)
        set(_webview2_arch x86_64)
    endif()
    execute_process(
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/../tools/package/webview2.py
            ${_webview2_arch} ${KUI_WEBVIEW2_FOLDER}
        RESULT_VARIABLE _webview2_result)
endif()
if(EXISTS "${KUI_WEBVIEW2_FOLDER}/WebView2.h")
    target_include_directories(kui SYSTEM PRIVATE "${KUI_WEBVIEW2_FOLDER}")
    target_compile_definitions(kui PRIVATE KUI_WEBVIEW2_FOLDER="${KUI_WEBVIEW2_FOLDER}")
else()
    message(WARNING "WebView2 is missing, so apps from this build cannot show web pages. "
        "Run tools/package/webview2.py, or pass KUI_WEBVIEW2_FOLDER.")
endif()
