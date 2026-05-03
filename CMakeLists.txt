cmake_minimum_required(VERSION 3.20)
project(spindlr LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "spindlr is a Windows-only application.")
endif()

# Static-link the CRT so the .exe runs without the VC++ redistributable.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus)
    add_compile_definitions(
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
endif()

set(SPINDLR_SOURCES
    src/main.cpp
    src/TrayIcon.cpp
    src/DiskCounters.cpp
    src/IconFactory.cpp
    src/PopupWindow.cpp
    src/SettingsDialog.cpp
    src/Config.cpp
    src/Notifier.cpp
    src/DarkMode.cpp
)

set(SPINDLR_HEADERS
    src/TrayIcon.h
    src/DiskCounters.h
    src/IconFactory.h
    src/PopupWindow.h
    src/SettingsDialog.h
    src/Config.h
    src/Notifier.h
    src/DarkMode.h
)

set(SPINDLR_RESOURCES
    res/spindlr.rc
)

add_executable(spindlr WIN32
    ${SPINDLR_SOURCES}
    ${SPINDLR_HEADERS}
    ${SPINDLR_RESOURCES}
)

target_include_directories(spindlr PRIVATE src)

target_link_libraries(spindlr PRIVATE
    pdh
    comctl32
    shell32
    gdiplus
    advapi32
    user32
    gdi32
    ole32
    shlwapi
    dwmapi
    uxtheme
)

# Subsystem already set by WIN32 above; ensure entry point is wWinMain.
if(MSVC)
    set_target_properties(spindlr PROPERTIES
        LINK_FLAGS "/ENTRY:wWinMainCRTStartup /MANIFEST:NO"
    )
endif()

# ---- Optional smoke-test console exe for the PDH layer ----
option(SPINDLR_BUILD_TESTS "Build standalone test executables" ON)

if(SPINDLR_BUILD_TESTS)
    add_executable(spindlr_pdhtest
        tests/pdh_smoke.cpp
        src/DiskCounters.cpp
        src/DiskCounters.h
    )
    target_include_directories(spindlr_pdhtest PRIVATE src)
    target_link_libraries(spindlr_pdhtest PRIVATE pdh)
endif()
