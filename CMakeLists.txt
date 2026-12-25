cmake_minimum_required(VERSION 3.20)
project(horeyeus_base VERSION 2.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_SOURCES
    src/bookmarks.cpp
    src/privacy_manager.cpp
)

if(APPLE)
    enable_language(OBJCXX)
    add_executable(horeyeus-base ${CORE_SOURCES} src/browser_ui_macos.mm src/main.cpp)
    set_source_files_properties(src/browser_ui_macos.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    # HOR EYE US Passkeys: Security (keychain / Secure Enclave keys), LocalAuthentication (Touch ID / password)
    target_link_libraries(horeyeus-base PRIVATE "-framework Cocoa" "-framework WebKit" "-framework QuartzCore" "-framework Security" "-framework LocalAuthentication")

    add_executable(horeyeus-launcher src/launcher.cpp)
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
elseif(WIN32)
    set(WEBVIEW2_DIR "" CACHE PATH "Path to extracted Microsoft.Web.WebView2 NuGet package")
    add_executable(horeyeus-base WIN32 ${CORE_SOURCES} src/browser_ui_windows.cpp src/main.cpp)
    if(MSVC)
        target_link_options(horeyeus-base PRIVATE "/ENTRY:mainCRTStartup")
    endif()
    if(WEBVIEW2_DIR)
        target_include_directories(horeyeus-base PRIVATE "${WEBVIEW2_DIR}/build/native/include")
        target_link_libraries(horeyeus-base PRIVATE "${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib")
    endif()
    target_link_libraries(horeyeus-base PRIVATE user32 gdi32 ole32 shlwapi advapi32 winhttp crypt32 bcrypt ws2_32 windowscodecs)

    add_executable(horeyeus-launcher src/launcher.cpp)
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
    target_link_libraries(horeyeus_base_tests PRIVATE ws2_32 winhttp crypt32 bcrypt advapi32)
    if(MSVC)
        # The test suite is one huge translation unit: it overflows the default object section limit (C1128).
        target_compile_options(horeyeus_base_tests PRIVATE /bigobj)
        target_compile_options(horeyeus-base PRIVATE /bigobj)  # browser_ui_windows.cpp with the 2.7.0 port parts: same limit
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
    pkg_check_modules(WEBKIT REQUIRED webkit2gtk-4.1)
    pkg_check_modules(SOUP REQUIRED libsoup-3.0)
    # HOR EYE US Passkeys: OpenSSL 3 libcrypto (EVP APIs)
    pkg_check_modules(CRYPTO REQUIRED libcrypto>=3.0)

    add_executable(horeyeus-base ${CORE_SOURCES} src/browser_ui.cpp src/main.cpp)
    target_include_directories(horeyeus-base PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(horeyeus-base PRIVATE ${WEBKIT_LIBRARIES} ${GTK3_LIBRARIES} ${SOUP_LIBRARIES} ${CRYPTO_LIBRARIES} ${CMAKE_DL_LIBS} pthread)

    add_executable(horeyeus-launcher src/launcher.cpp)
    add_executable(horeyeus_base_tests ${CORE_SOURCES} tests/test_suite.cpp)
    target_include_directories(horeyeus_base_tests PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(horeyeus_base_tests PRIVATE ${WEBKIT_LIBRARIES} ${GTK3_LIBRARIES} ${SOUP_LIBRARIES} ${CRYPTO_LIBRARIES} ${CMAKE_DL_LIBS} pthread)
endif()

enable_testing()
add_test(NAME HoreyeusBaseUnitTests COMMAND horeyeus_base_tests)
