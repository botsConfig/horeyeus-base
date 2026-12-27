cmake_minimum_required(VERSION 3.20)
project(horeyeus_base VERSION 2.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_SOURCES
    src/bookmarks.cpp
    src/privacy_manager.cpp
)

if(APPLE)
    enable_language(OBJCXX)
    add_executable(perow ${CORE_SOURCES} src/browser_ui_macos.mm src/main.cpp)
    set_source_files_properties(src/browser_ui_macos.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    # HOR EYE US Passkeys: Security (keychain / Secure Enclave keys), LocalAuthentication (Touch ID / password)
    target_link_libraries(perow PRIVATE "-framework Cocoa" "-framework WebKit" "-framework QuartzCore" "-framework Security" "-framework LocalAuthentication")

    add_executable(perow-launcher src/launcher.cpp src/launcher_ui_macos.mm)
    set_source_files_properties(src/launcher_ui_macos.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(perow-launcher PRIVATE "-framework Cocoa")
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
elseif(WIN32)
    set(WEBVIEW2_DIR "" CACHE PATH "Path to extracted Microsoft.Web.WebView2 NuGet package")
    set(PEROW_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/scripts/installers/perow.manifest")
    # MSVC (CMake >= 3.4) embeds a .manifest listed as a source: per-monitor DPI, Common-Controls v6, long paths.
    add_executable(perow WIN32 ${CORE_SOURCES} src/browser_ui_windows.cpp src/main.cpp ${PEROW_MANIFEST})
    if(MSVC)
        target_link_options(perow PRIVATE "/ENTRY:mainCRTStartup")
        # browser_ui_windows.cpp includes every page header: past MSVC's default section limit (C1128).
        target_compile_options(perow PRIVATE /bigobj)
    endif()
    if(WEBVIEW2_DIR)
        target_include_directories(perow PRIVATE "${WEBVIEW2_DIR}/build/native/include")
        target_link_libraries(perow PRIVATE "${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib")
    endif()
    target_link_libraries(perow PRIVATE user32 gdi32 ole32 shlwapi advapi32 winhttp crypt32 bcrypt ws2_32 windowscodecs comdlg32)

    add_executable(perow-launcher src/launcher.cpp ${PEROW_MANIFEST})
    target_link_libraries(perow-launcher PRIVATE user32 gdi32 comctl32 winhttp crypt32 bcrypt advapi32 ws2_32 shlwapi ole32)
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
    target_link_libraries(horeyeus_base_tests PRIVATE ws2_32 winhttp crypt32 bcrypt advapi32)
    if(MSVC)
        # The suite is one translation unit with more sections than the default object format holds (C1128).
        target_compile_options(horeyeus_base_tests PRIVATE /bigobj)
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
    pkg_check_modules(WEBKIT REQUIRED webkit2gtk-4.1)
    pkg_check_modules(SOUP REQUIRED libsoup-3.0)
    # HOR EYE US Passkeys: OpenSSL 3 libcrypto (EVP APIs)
    pkg_check_modules(CRYPTO REQUIRED libcrypto>=3.0)

    add_executable(perow ${CORE_SOURCES} src/browser_ui.cpp src/main.cpp)
    target_include_directories(perow PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(perow PRIVATE ${WEBKIT_LIBRARIES} ${GTK3_LIBRARIES} ${SOUP_LIBRARIES} ${CRYPTO_LIBRARIES} ${CMAKE_DL_LIBS} pthread)

    add_executable(perow-launcher src/launcher.cpp)
    target_compile_definitions(perow-launcher PRIVATE PEROW_LAUNCHER_GTK=1)
    target_include_directories(perow-launcher PRIVATE ${GTK3_INCLUDE_DIRS})
    target_link_libraries(perow-launcher PRIVATE ${GTK3_LIBRARIES})
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
    target_include_directories(horeyeus_base_tests PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(horeyeus_base_tests PRIVATE ${WEBKIT_LIBRARIES} ${GTK3_LIBRARIES} ${SOUP_LIBRARIES} ${CRYPTO_LIBRARIES} ${CMAKE_DL_LIBS} pthread)
endif()

enable_testing()
add_test(NAME HoreyeusBaseUnitTests COMMAND horeyeus_base_tests)
